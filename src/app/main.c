/*
 * main.c - the sintranx program: a desktop with windows inside it and a taskbar.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * The host window is the desktop. The window manager (src/desktop/wm.h) keeps where each
 * window is and what a click hits; this file draws it and sends keys to the front window.
 * Each terminal window has its own console and runs its own sintranx shell on a thread of its
 * own; the shell talks to its console only. Text uses SDL's own 8x8 debug font
 * (SDL_RenderDebugText): in a terminal at the window's scale (default 2, larger when the
 * window is maximised; a terminal is always 80 x 25 and grows only by its font), at its own
 * size in title bars and the taskbar. A TDV font comes with the TDV terminal (plan section 7).
 *
 * Threads: this thread (SDL, UI) owns the window manager and the terminal list. A shell
 * thread touches only its own console (console.h guards it with a mutex).
 */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <limits.h>
#include <mon_log.h>
#include <signal.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "files.h"
#include "initial_commands.h"
#include "service_file.h"
#include "services_tool.h"
#include "terminals_tool.h"
#include "drives_tool.h"
#include "about_tool.h"
#include "sysinfo.h"
#include "inspector.h"
#include "network_tool.h"
#include "time_tool.h"
#include "users_tool.h"
#include "vm_manager.h"
#include "vm_tool.h"
#include "wincall.h"
#include "windemo.h"
#include "drawdemo.h"
#include "editor.h"
#include "cliptext.h"
#include "console.h"
#include "shell.h"
#include "batch.h"
#include "admin.h"
#include "core.h"
#include "sx_discs.h"
#include "kernel.h"
#include "keyboard_setting.h"
#include "keys_tool.h"
#include "desktop_setting.h"
#include "desktop_tool.h"
#include "control_panel.h"
#include "help_tool.h"
#include "logout.h"
#include "menubar.h"
#include "mcp.h"
#include "native_programs.h"
#include "notice.h"
#include "page.h"
#include "password.h"
#include "pointer.h"
#include "proc.h"
#include "reaper.h"
#include "run.h"
#include "tad.h"
#include "session.h"
#include "ssh.h"
#include "tasks.h"
#include "wm.h"
#ifdef SX_HAVE_FA
#include "fa.h"
#endif
#ifdef SX_HAVE_XLINK
#include "xlink.h"
#endif

#include "retroterm/rt_render.h"
#include "retroterm/rt_vk_render.h"

#define FONT_PX        8    /* SDL's debug font: 8 x 8 pixels at scale 1 */
/* A TDV 2200 screen as rt_render draws it: 80 x 25 cells of 8 x 14 pixels at scale 1. */
#define TERM_BASE_W    640
#define TERM_BASE_H    350
/* The most pixels a terminal's picture has: a VT100 is 24 rows of 10 scan lines drawn twice
 * (rt_render_look: scale_y 2), 640 x 480. Shown in the same window area as a TDV 2200's
 * 640 x 350, as both are the same screen size on the desk. */
#define TERM_PIX_MAX_H 480
/* The task manager: 80 x 25 characters of SDL's debug font, rows TASKS_ROW_PX apart (the font's
 * descenders reach its 8th pixel row, so rows 8 apart ran into each other), and a margin of
 * TASKS_MARGIN on every side. */
#define TASKS_ROW_PX   10
#define TASKS_MARGIN   4
#define TASKS_BASE_W   ((SX_CONSOLE_COLS * FONT_PX) + (2 * TASKS_MARGIN))
#define TASKS_BASE_H   ((SX_CONSOLE_ROWS * TASKS_ROW_PX) + (2 * TASKS_MARGIN))
/* PLAN O4: the list scrolls; the window shows TASKS_SHOWN rows of it and a last row that says
 * which rows are shown and how to end a program. TASKS_LINES holds the longest list: every entry
 * with a what of SX_TASK_WHAT_MAX (96) in 4 rows (the what column starts at most at 2 + 32 + 1 +
 * 16 + 1 = 52, leaving 28 of 80), the headings, (none) and empty rows. */
#define TASKS_SHOWN    (SX_CONSOLE_ROWS - 1)
#define TASKS_LINES    ((4 * SX_TASKS_MAX) + (3 * SX_TASK_GROUPS))
#define FILES_BASE_W   960 /* the file browser's contents at scale 1, pixels */
#define FILES_BASE_H   480
#define TERM_DEF_SCALE 2.0f /* the default font size: 16 x 16 pixel cells */
#define DESK_W 1600 /* the desktop size at start, unless --size gives another */
#define DESK_H 1000
#define DESK_MAX 16384 /* the largest --size side taken, pixels */

/* --size WIDTHxHEIGHT: two decimal numbers from 1 to DESK_MAX with an x between, nothing else. */
static bool desk_size_parse(const char *text, int *w, int *h)
{
    char *end = NULL;
    const unsigned long a = SDL_strtoul(text, &end, 10);
    if (end == text || *end != 'x')
    {
        return false;
    }
    const char *second = end + 1;
    const unsigned long b = SDL_strtoul(second, &end, 10);
    if (end == second || *end != '\0' || a == 0 || b == 0 || a > DESK_MAX || b > DESK_MAX)
    {
        return false;
    }
    *w = (int)a;
    *h = (int)b;
    return true;
}

/* One terminal window's contents. */
typedef struct
{
    SxConsole *con;
    SDL_Thread *shell;
    int number;  /* TERM <number> in the title */
    int task_id; /* its entry in the task list; -1 when it has none */
    SxSession *session; /* its SINTRAN session (run.h); NULL when programs cannot run */
    SDL_AtomicInt exited; /* not 0: the main loop closes the window (close_exited); no shell
                           * sets it since EXIT and LOGOUT keep the window (owner, 2026-12-13) */
    bool console; /* the window of terminal 1: its console s_console1 is kept when it closes */
    uint32_t console_login; /* the console window: the desktop log-in session its "Log in on
                             * console" was chosen in; 0 while it is only the log (no log-in) */
    /* The picture (UI thread only): the screen copied from the console, drawn by rt_render
     * into pixels, shown as a texture. The texture is freed by terminal_end, on this thread. */
    RtScreen *screen;
    RtPainter painter;
    uint32_t *pixels;
    SDL_Texture *texture;
    int tex_w; /* the texture's size: rt_render_size of the model's screen (draw_terminal) */
    int tex_h;
    RtVKeyboard keyboard; /* the on-screen keyboard's state for this terminal (SHIFT, CAPS) */
    int keyboard_window;  /* the window of its on-screen keyboard; 0: not open */
    SxKeyboardUser look;  /* this window's colours (has_colours, colours), from the user's
                           * KEYBOARD:SXCF when it opens or the file changes (UI thread only) */
    void *ending_next;    /* the next on s_terms_ending while the reaper ends it (under s_end_lock) */
} Terminal;

/* The terminals closed whose end the reaper has not finished yet (terminal_end puts one on,
 * terminal_reap takes it off once its SINTRAN session is gone). terminal_close (MCP) waits until
 * its terminal is off the list, so its terminal number is free when the answer comes: a window
 * opened next takes the first free number (ndmonlib mon_session_add), and before this wait it
 * got 36 (44B) instead of 1 when the old session was still on SINTRAN's list. */
static SDL_Mutex *s_end_lock;
static SDL_Condition *s_end_cond;
static void *s_terms_ending;

/* A terminal's on-screen TDV 2200 keyboard (rt_vk_render). It never takes the keyboard focus
 * (sx_wm_set_no_focus): the keys typed go on to the terminal. term is NULL once the terminal
 * has ended; keyboards_sync then closes the window. UI thread only. */
typedef struct
{
    Terminal *term;
    int percent;           /* the scale it is drawn at, RT_VK_PERCENT_MIN .. _MAX */
    int pix_w;             /* the pixels at that scale (rt_vk_render_size) */
    int pix_h;
    uint32_t *pixels;
    SDL_Texture *texture;
    bool drawn;            /* the pixels show the state below */
    RtVKeyboard state;     /* the terminal's keyboard as drawn */
    RtLampState lamps[RT_LAMPS];
    uint32_t blink;        /* half seconds of SDL_GetTicks as drawn: lamps blink */
} KeyboardWin;

/* A file browser window: the program's number (program.h) and what it draws. */
typedef struct
{
    SxFiles *files;
    uint32_t number;
    SxMenuBar bar; /* its menu bar (FILES_MENUS) */
} FilesWin;

/* The file browser's menu bar: File Open (the chosen file, as a double click), Close. */
static const char *const FILES_FILE_ITEMS[] = {"Open", "Close"};
static const SxMenuDef FILES_MENUS[] = {
    {"File", FILES_FILE_ITEMS, 2},
};

/* Everything that runs, for the task manager (system/tasks.h). Made before any terminal and
 * freed after the last one. */
static SxTasks *s_tasks;

/* The keyboard language of every terminal window: (SYSTEM)KEYBOARD:SXCF, read at the start
 * (session/keyboard_setting.h); Norwegian without one (owner, 2026-12-03). */
static RtLanguage s_language = SX_KEYBOARD_DEFAULT;

/* The desktop user's own keyboard file, (USER)KEYBOARD:SXCF: the ALT keys, and a language that
 * takes the place of s_language (session/keyboard_setting.h). Read at log-in and again when the
 * Keyboard keys window saved it (s_keys_changed, set on that window's thread). */
static SxKeyboardUser s_user_keys;
static SDL_AtomicInt s_keys_changed;
static SxKeysHost s_keys_host;
/* The Desktop settings window's host: the user's @ prompt keys, read by shell.c when a terminal
 * opens; the desktop has nothing to read again. */
static SxDesktopHost s_desk_host;
#define DESKTOP_BACKDROP 0x143C5Au /* the desktop's colour: 20, 60, 90 */
#define DESKTOP_TASKBAR  0x282830u /* the taskbar's colour: 40, 40, 48 */
static SxControlPanelHost s_panel_host; /* the Control Panel opens start menu rows */
static SxNetworkHost s_network_host;    /* the Network window (network_tool.h) */

/* The XMSG link as the start made it, for the Network window: the setting's words (written once
 * at the start, before any window can open), and the link while it runs (NULL before the start
 * and from the stop on). */
static char s_link_lines[2048] = "Link: none (no key \"link\" in SINTRANX/settings/XMSG.json)";
static void *s_xlink_live; /* SDL_GetAtomicPointer / SDL_SetAtomicPointer */

/* SxNetworkHost.link_text: the setting's lines, then whether the link runs or why it stopped. */
static void network_link_text(void *ctx, char *out, size_t n)
{
    (void)ctx;
#ifdef SX_HAVE_XLINK
    SxXlink *x = SDL_GetAtomicPointer(&s_xlink_live);
    char stop[256] = "";
    if (x != NULL)
    {
        sx_xlink_stop_text(x, stop, sizeof stop);
        (void)snprintf(out, n, "%s\nState: %s%s", s_link_lines, (stop[0] == '\0') ? "running" : "stopped: ",
                       stop);
        return;
    }
    (void)snprintf(out, n, "%s", s_link_lines);
#else
    (void)snprintf(out, n, "Link: no XMSG link code in this build");
#endif
}

/* The log-in sessions (session/session.h), and the one the desktop shows; 0: none. */
static SxLogins *s_logins;
static uint32_t s_login;

/* The log-in page (login/page.h), and what its form is for. It is shown while s_login is 0, and
 * for a change of password over the desktop. */
typedef enum
{
    PAGE_LOGIN,  /* user and password */
    PAGE_CHOOSE, /* his password has only SINTRAN's word: he must choose one */
    PAGE_CHANGE, /* Change password, from the start menu */
    PAGE_SHUTDOWN, /* user and password of an admin who wants a shutdown */
    PAGE_ASK,      /* a shutdown asks about what still runs */
    PAGE_DOWN      /* shutting down: nothing to do */
} PageMode;

#define PAGE_NOTE_FIT 51u /* characters in a note that the page shows (login/page.c) */

static SxPage s_page;
static PageMode s_page_mode;

static bool page_is_shown(void)
{
    return s_login == 0 || s_page_mode == PAGE_CHANGE;
}

/* Ends closed terminals, so this thread does not wait for what runs in them. */
static SxReaper *s_reaper;

/* Runs programs (run.h). Made after the SINTRAN core started, before any terminal; NULL when
 * the core or the machine did not start (the shell then says a program cannot be run). */
static SxRunner *s_runner;

/* MON 175B: the windows programs open (win/wincall.h). A program window's content pointer is
 * its 175B handle. */
static SxWinService *s_win;

/* The process records of running programs (proc/proc.h): their numbers and what they hold. */
static SxProcTable *s_procs;

/* The subsystems and the programs they run (subsys/program.h): the runner's, or one with the
 * native programs only when the SINTRAN core did not start. */
static SxSubsystems *s_subsystems;

/* The program window (MON 175B) that got the last mouse press, by desktop id, -1 none: it gets
 * the moves and the release too, wherever the mouse is by then. */
static int s_mouse_window = -1;

/* The terminal window where a mouse drag marks text (sx_console_select_*), by desktop id; -1
 * none. The marked text goes to the clipboard when the button comes up. */
static int s_select_window = -1;

/* The services (services.h): the ssh server is the first (ssh.h, sx_ssh_service_add). Their
 * records are SINTRAN files (service_file.h); the Services tool (services_tool.h) works on them. */
static SxServices *s_services;
static SxServiceFiles *s_svc_files;
static SxSvcHost s_svc_host;

static void menu_up(SxWm *wm);

/* A shutdown (plan-sessions.md section 4). */
static struct
{
    enum
    {
        SHUTDOWN_NONE,
        SHUTDOWN_ASKING, /* programs close, or a question is shown */
        SHUTDOWN_ENDING,
        SHUTDOWN_DONE,  /* all has ended: the loop ends */
        SHUTDOWN_FORCED /* not all has ended in time: the process ends as it is */
    } phase;
    uint32_t session; /* asking: the session shown when it began */
    uint32_t box;     /* the question's program number, 0 not yet */
    Uint64 ask_at;
    SxLogoutAsked asked;
    SDL_AtomicInt answer; /* SX_QUESTION_ */
    Uint64 since;         /* ending: the stage's start */
    bool system;          /* ending: the sessions have ended, session 0's programs are next */
    uint64_t asked_at;
    SDL_AtomicInt ssh_gone;
} s_shutdown;

/* The question whether the desktop's user is an admin, on its thread. */
static struct
{
    SDL_Thread *thread; /* NULL: none */
    SDL_AtomicInt done;
    char user[SX_LOGIN_USER_MAX];
    uint32_t session;
    Uint64 since;
    bool told; /* that it takes long */
    bool yes;
} s_admin;

/* SIGINT or SIGTERM came: the host wants sintranx to end now, without a question. */
static volatile sig_atomic_t s_signal;

static void on_signal(int number)
{
    (void)number;
    s_signal = 1;
}

/* Quit and SIGTERM end without a question, but the teardown after the loop waits for every
 * program's thread and for the kernel thread; a monitor call that never returns would hold it
 * for good (BUGS S23). This watch gives the teardown the shutdown's own time limit
 * (SHUTDOWN_LIMIT_MS, defined further down; 10 s) and then ends the process as it is, as a forced
 * shutdown does (SHUTDOWN_FORCED: threads run on that never end, nothing may be freed under them). */
static SDL_Semaphore *s_teardown_done;

static int SDLCALL teardown_watch(void *arg)
{
    const Sint32 limit_ms = (Sint32)(intptr_t)arg;
    if (!SDL_WaitSemaphoreTimeout(s_teardown_done, limit_ms))
    {
        SDL_Log("quit: the teardown did not end in %d ms (a call that does not return, BUGS S23); "
                "the process ends as it is",
                (int)limit_ms);
        _Exit(1);
    }
    return 0;
}

/* The MCP server (mcp.h): scripts and tests drive the terminals from outside. NULL when port
 * 5800 was taken; the program then runs without it. */
static SxMcp *s_mcp;

/* The user of the log-in session the desktop shows. */
static const char *login_user_name(void)
{
    static SxLoginInfo info;
    return (sx_login_info(s_logins, s_login, &info) == 0) ? info.user : "";
}

static int SDLCALL shell_thread(void *arg)
{
    Terminal *t = arg;
    for (;;)
    {
        const int rc = sx_shell_run(t->con, s_runner, t->session);
        if (rc != 2)
        {
            return rc; /* 0: the window closed */
        }
        /* LOGOUT ends the user on this terminal only (owner, 2026-12-13): the window and the
         * desktop stay, and the terminal waits for ESCAPE and a log-in, as on SINTRAN III (lane 2:
         * the time line, --EXIT--, then nothing until ESCAPE). */
        if (sx_session_terminal_relogin(s_runner, t->session) != 0)
        {
            return 0; /* the window closed while it waited */
        }
    }
}

/* The console window after "Log in on console" (owner decision 2026-12-11): terminal 1 as on a
 * SINTRAN III machine - silent until ESCAPE, then the log-in (run.h sx_session_console_login), any
 * user of USERS.JSON. After LOGOUT (or EXIT) the session ends and terminal 1 waits for ESCAPE
 * again; the window stays. The thread owns the session: t->session stays NULL for the console
 * window; the MCP tool run gets it while it lasts (sx_mcp_set_session). Ends when the window closes (the console is
 * closed: the wait or the shell returns -1). */
static int SDLCALL console_thread(void *arg)
{
    Terminal *t = arg;
    for (;;)
    {
        SxSession *s = sx_session_console_login(s_runner, t->console_login);
        if (s == NULL)
        {
            return -1;
        }
        sx_mcp_set_session(s_mcp, t->number, s); /* the run tool, while he is logged in */
        const int rc = sx_shell_run(t->con, s_runner, s);
        sx_mcp_set_session(s_mcp, t->number, NULL);
        sx_session_destroy(s_runner, s);
        if (rc <= 0)
        {
            return rc; /* 0: the window closed */
        }
    }
}

/* Turn one SDL key event into the byte a terminal sends, or an SX_KEY_ code for a cursor or
 * editing key. Returns -1 for keys that send nothing here (printable keys come as
 * SDL_EVENT_TEXT_INPUT instead). */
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
    case SDLK_UP:
        return (int)SX_KEY_UP;
    case SDLK_DOWN:
        return (int)SX_KEY_DOWN;
    case SDLK_LEFT:
        return (int)SX_KEY_LEFT;
    case SDLK_RIGHT:
        return (int)SX_KEY_RIGHT;
    case SDLK_HOME:
        return (int)SX_KEY_HOME;
    case SDLK_END:
        return (int)SX_KEY_END;
    case SDLK_DELETE:
        return (int)SX_KEY_DELETE;
    default:
        break;
    }
    /* Ctrl + letter sends the control byte (Ctrl-A 001 .. Ctrl-Z 032). */
    if (((k->mod & SDL_KMOD_CTRL) != 0) && (k->key >= SDLK_A) && (k->key <= SDLK_Z))
    {
        return (int)(k->key - SDLK_A) + 1;
    }
    return -1;
}

/* The RT_HOST_ code (rt_keys.h) of an SDL key, for the bytes a TDV 2200 sends for it while a
 * program runs; 0 for a key that has none. */
static int sdl_host_key(SDL_Keycode key)
{
    if (key >= SDLK_A && key <= SDLK_Z)
    {
        return 'A' + (int)(key - SDLK_A);
    }
    if (key >= SDLK_0 && key <= SDLK_9)
    {
        return '0' + (int)(key - SDLK_0);
    }
    if (key >= SDLK_F1 && key <= SDLK_F12)
    {
        return RT_HOST_F1 + (int)(key - SDLK_F1);
    }
    if (key >= SDLK_KP_1 && key <= SDLK_KP_9)
    {
        return RT_HOST_PAD_0 + 1 + (int)(key - SDLK_KP_1);
    }
    // clang-format off
    static const struct { SDL_Keycode sdl; int host; } MAP[] = {
        {SDLK_BACKSPACE, RT_HOST_BACKSPACE}, {SDLK_TAB, RT_HOST_TAB},
        {SDLK_RETURN, RT_HOST_RETURN},       {SDLK_ESCAPE, RT_HOST_ESCAPE},
        {SDLK_SPACE, RT_HOST_SPACE},         {SDLK_PAGEUP, RT_HOST_PAGEUP},
        {SDLK_PAGEDOWN, RT_HOST_PAGEDOWN},   {SDLK_END, RT_HOST_END},
        {SDLK_HOME, RT_HOST_HOME},           {SDLK_LEFT, RT_HOST_LEFT},
        {SDLK_UP, RT_HOST_UP},               {SDLK_RIGHT, RT_HOST_RIGHT},
        {SDLK_DOWN, RT_HOST_DOWN},           {SDLK_PRINTSCREEN, RT_HOST_PRINT},
        {SDLK_INSERT, RT_HOST_INSERT},       {SDLK_DELETE, RT_HOST_DELETE},
        {SDLK_KP_0, RT_HOST_PAD_0},          {SDLK_KP_MULTIPLY, RT_HOST_PAD_MULTIPLY},
        {SDLK_KP_PLUS, RT_HOST_PAD_PLUS},    {SDLK_KP_COMMA, RT_HOST_PAD_COMMA},
        {SDLK_KP_MINUS, RT_HOST_PAD_MINUS},  {SDLK_KP_PERIOD, RT_HOST_PAD_PERIOD},
        {SDLK_KP_DIVIDE, RT_HOST_PAD_DIVIDE}, {SDLK_KP_ENTER, RT_HOST_PAD_ENTER},
    };
    // clang-format on
    for (size_t i = 0; i < SDL_arraysize(MAP); i++)
    {
        if (MAP[i].sdl == key)
        {
            return MAP[i].host;
        }
    }
    return 0;
}

/* The RT_MOD_ bits of SDL's modifier state. */
static unsigned sdl_host_mods(SDL_Keymod mod)
{
    unsigned m = 0;
    m |= ((mod & SDL_KMOD_SHIFT) != 0) ? (unsigned)RT_MOD_SHIFT : 0u;
    m |= ((mod & SDL_KMOD_CTRL) != 0) ? (unsigned)RT_MOD_CTRL : 0u;
    m |= ((mod & SDL_KMOD_ALT) != 0) ? (unsigned)RT_MOD_ALT : 0u;
    m |= ((mod & SDL_KMOD_CAPS) != 0) ? (unsigned)RT_MOD_CAPS : 0u;
    return m;
}

/* SINTRAN III's terminal 1, the operator console (owner, 2026-12-10): made at the start, before
 * the initial commands, which print their texts on it (initial_commands.h); kept until the end,
 * so the window on terminal 1 shows them whenever it opens (terminal_open, menu_console). NULL:
 * no runner. */
static SxConsole *s_console1;

/* Open a terminal window. console: the console window, on terminal 1 with s_console1. */
static Terminal *terminal_open_as(SxWm *wm, int number, bool console)
{
    if (console && s_console1 == NULL)
    {
        return NULL;
    }
    Terminal *t = SDL_calloc(1, sizeof *t);
    if (t == NULL)
    {
        return NULL;
    }
    t->number = number;
    t->console = console;
    if (console)
    {
        sx_console_reopen(s_console1); /* closed by the window that was open before, if any */
    }
    t->con = console ? s_console1 : sx_console_create(); /* a TDV 2200 (owner, 2026-12-03) */
    t->screen = SDL_calloc(1, sizeof *t->screen);
    t->pixels = SDL_calloc((size_t)TERM_BASE_W * TERM_PIX_MAX_H, sizeof *t->pixels);
    const RtLanguage language = s_user_keys.has_language ? s_user_keys.language : s_language;
    t->keyboard.language = language;
    sx_console_set_language(t->con, language);
    sx_console_set_keymap(t->con, &s_user_keys.keys);
    t->look = s_user_keys;
    if (t->con == NULL || t->screen == NULL || t->pixels == NULL)
    {
        sx_console_destroy(console ? NULL : t->con);
        SDL_free(t->screen);
        SDL_free(t->pixels);
        SDL_free(t);
        return NULL;
    }
    char title[SX_WM_TITLE_MAX + 1];
    (void)snprintf(title, sizeof title, "TERM %d", number); /* the console's too: a terminal */
    const int id = sx_wm_open(wm, title, SX_CONTENT_TERMINAL, t, TERM_BASE_W, TERM_BASE_H,
                              TERM_DEF_SCALE, s_login);
    if (id < 0)
    {
        sx_console_destroy(console ? NULL : t->con);
        SDL_free(t->screen);
        SDL_free(t->pixels);
        SDL_free(t);
        return NULL;
    }
    (void)sx_wm_set_keyboard_box(wm, id, true); /* opens its on-screen keyboard */
    (void)sx_wm_set_menu_box(wm, id, true);     /* its Terminal menu (terminal_menu_open) */
    /* PLAN O3: its border sizes it; the scale changes, so the 80 x 25 screen and its font fill
     * the window (draw_terminal scales the 640 x 350 picture to the content). */
    (void)sx_wm_set_scalable(wm, id, true);
    /* The console window opens as the log only (owner decision 2026-12-11): no session and no
     * shell until "Log in on console" (console_login_start). */
    t->session = console ? NULL
                         : sx_session_create(s_runner, t->con, login_user_name(), s_login); /* NULL: no runner */
    /* No terminal type is set here: MON 16B reads the terminal's logical-device record (ndmonlib
     * mon_device_records.h, start values from the root's DEVICES.JSON; 0 when it gives none), as the
     * owner decided on 2026-12-12. */
    if (!console)
    {
        t->shell = SDL_CreateThread(shell_thread, "shell", t);
        if (t->shell == NULL)
        {
            SDL_Log("shell thread: %s", SDL_GetError());
        }
    }
    (void)sx_mcp_add_terminal(s_mcp, number, t->con, t->session); /* NULL server: nothing */
    t->task_id = sx_tasks_add(s_tasks, SX_TASK_USER, title, login_user_name(),
                              console              ? "console log"
                              : (t->shell != NULL) ? "shell"
                                                   : "shell did not start",
                              s_login);
    return t;
}

/* The console window's id on the desktop, or -1 when none is open. */
static int console_window(const SxWm *wm)
{
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *win = &wm->windows[i];
        if (win->kind == SX_CONTENT_TERMINAL && ((const Terminal *)win->content)->console)
        {
            return win->id;
        }
    }
    return -1;
}

/* Whether a console window is still being ended by the reaper (its session may hold terminal 1). */
static bool console_ending(void)
{
    bool ending = false;
    SDL_LockMutex(s_end_lock);
    for (const Terminal *t = s_terms_ending; t != NULL; t = t->ending_next)
    {
        ending = ending || t->console;
    }
    SDL_UnlockMutex(s_end_lock);
    return ending;
}

/* A new terminal window, logged in as the desktop's user on the first free terminal other than
 * terminal 1 (run.h sx_runner_set_console). Terminal 1 is the console window's only (owner
 * decision 2026-12-11: start menu, System tools, Console). */
static Terminal *terminal_open(SxWm *wm, int number)
{
    return terminal_open_as(wm, number, false);
}

/* "Log in on console" (the console window's Terminal menu, MCP console_login): terminal 1 now
 * waits for ESCAPE and a SINTRAN log-in (console_thread). The session belongs to the desktop
 * log-in session that chose it. 0; -1 when t is no console window or its log-in is started. */
static int console_login_start(Terminal *t)
{
    if (t == NULL || !t->console || t->shell != NULL || s_runner == NULL)
    {
        return -1;
    }
    t->console_login = s_login;
    t->shell = SDL_CreateThread(console_thread, "console", t);
    if (t->shell == NULL)
    {
        SDL_Log("console thread: %s", SDL_GetError());
        t->console_login = 0;
        return -1;
    }
    return 0;
}

/* The reaper's part of a terminal's end: wait for its shell and free it. */
static void terminal_reap(void *arg)
{
    Terminal *t = arg;
    if (t->shell != NULL)
    {
        SDL_WaitThread(t->shell, NULL);
    }
    sx_mcp_remove_terminal(s_mcp, t->number); /* waits until no tool call uses it */
    sx_session_destroy(s_runner, t->session);
    /* Its session is off SINTRAN's list: off s_terms_ending, and a terminal_close waiting for it
     * answers (host_close_terminal). */
    SDL_LockMutex(s_end_lock);
    for (void **at = &s_terms_ending; *at != NULL; at = &((Terminal *)*at)->ending_next)
    {
        if (*at == t)
        {
            *at = t->ending_next;
            break;
        }
    }
    SDL_BroadcastCondition(s_end_cond);
    SDL_UnlockMutex(s_end_lock);
    if (!t->console)
    {
        sx_console_destroy(t->con); /* the console window's stays: s_console1 */
    }
    (void)sx_tasks_remove(s_tasks, t->task_id); /* -1 when it had no entry: nothing to do */
    SDL_free(t->screen);
    SDL_free(t->pixels);
    SDL_free(t);
}

/* End a terminal. The window must already be off the desktop. Does not wait for its end. */
static void terminal_end(Terminal *t)
{
    if (t == NULL)
    {
        return;
    }
    if (t->texture != NULL)
    {
        SDL_DestroyTexture(t->texture); /* made on this thread; the reaper may not touch it */
        t->texture = NULL;
    }
    sx_session_abort(t->session); /* a program running there ends at its next slice */
    sx_console_close(t->con);     /* the shell's (or the program's) key read returns -1 */
    sx_mcp_hide_terminal(s_mcp, t->number);
    SDL_LockMutex(s_end_lock);
    t->ending_next = s_terms_ending;
    s_terms_ending = t;
    SDL_UnlockMutex(s_end_lock);
    sx_reaper_add(s_reaper, terminal_reap, t);
}

/* Any thread: is the terminal with this window number still ending (on s_terms_ending)? Under
 * s_end_lock. */
static bool terminal_ending(int number)
{
    for (const void *at = s_terms_ending; at != NULL; at = ((const Terminal *)at)->ending_next)
    {
        if (((const Terminal *)at)->number == number)
        {
            return true;
        }
    }
    return false;
}

static void fill(SDL_Renderer *r, SxRect rc, Uint8 red, Uint8 green, Uint8 blue)
{
    SDL_FRect f = {(float)rc.x, (float)rc.y, (float)rc.w, (float)rc.h};
    SDL_SetRenderDrawColor(r, red, green, blue, 255);
    SDL_RenderFillRect(r, &f);
}

static void text(SDL_Renderer *r, int x, int y, const char *s)
{
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
    SDL_RenderDebugText(r, (float)x, (float)y, s);
}

/* A terminal's screen: copied from its console (rt_term_copy), the rows that changed drawn by
 * rt_render into the terminal's pixels, those put into its texture, the texture scaled into
 * the content rectangle. The cursor is shown in the front window only. */
static void draw_terminal(SDL_Renderer *r, SxRect area, Terminal *t, bool front)
{
    (void)sx_console_copy(t->con, t->screen);
    if (!front)
    {
        t->screen->state.cursor_visible = false; /* the copy only; the next copy sets it */
    }
    /* The picture's size is the model's: a TDV 2200 640 x 350, a VT100 640 x 480
     * (rt_render_size); a switch of model (terminal_set_emulation) makes a new texture. */
    RtLook look = rt_render_look(t->screen->model);
    sx_keyboard_user_look(&t->look, &look); /* the colours of KEYBOARD:SXCF, if it has some */
    int pw = 0;
    int ph = 0;
    rt_render_size(t->screen, &look, &pw, &ph);
    if (pw <= 0 || ph <= 0 || pw > TERM_BASE_W || ph > TERM_PIX_MAX_H)
    {
        fill(r, area, 0, 0, 0);
        return;
    }
    if (t->texture != NULL && (t->tex_w != pw || t->tex_h != ph))
    {
        SDL_DestroyTexture(t->texture);
        t->texture = NULL;
    }
    if (t->texture == NULL)
    {
        t->texture =
            SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, pw, ph);
        if (t->texture == NULL)
        {
            fill(r, area, 0, 0, 0);
            return;
        }
        t->tex_w = pw;
        t->tex_h = ph;
        (void)SDL_SetTextureScaleMode(t->texture, SDL_SCALEMODE_NEAREST);
        SDL_memset(&t->painter, 0, sizeof t->painter); /* new pixels: draw everything */
    }
    const RtSurface surface = {t->pixels, pw, ph, (size_t)pw * 4u, RT_PIXEL_ARGB32};
    /* The text marked with the mouse is drawn inverted by rt_render (sx_console_selection). */
    RtSelection marked;
    sx_console_selection(t->con, &marked);
    const RtPaint paint = {.selection = marked.on ? &marked : NULL,
                           .now_ms = (uint32_t)SDL_GetTicks()};
    if (rt_render_paint(&t->painter, t->screen, &look, &surface, &paint) > 0)
    {
        (void)SDL_UpdateTexture(t->texture, NULL, t->pixels, pw * 4);
    }
    const SDL_FRect dst = {(float)area.x, (float)area.y, (float)area.w, (float)area.h};
    (void)SDL_RenderTexture(r, t->texture, NULL, &dst);
}

/* ---- the task manager (PLAN O4, BUGS S66) ----
 * The whole list is formatted (sx_tasks_format_ids, every row with its entry's id); the window
 * shows TASKS_SHOWN rows of it from the view's top row, and a last row. A left click chooses the
 * entry under it, the wheel and Page Up / Page Down scroll, Up / Down choose the entry above or
 * below, Delete ends the chosen one: a terminal's running program as ESCAPE does
 * (sx_session_abort), a program of this log-in as log-out does (sx_program_stop). Services and
 * system parts are not ended here; the last row says so. */

typedef struct
{
    int window; /* the task manager's window id; 0 a free slot */
    int top;    /* the first row shown */
    int chosen; /* the chosen entry's id; 0 none */
    char said[SX_CONSOLE_COLS + 1]; /* the last row after Delete; "" the usual text */
    SxMenuBar bar; /* its menu bar (TASKS_MENUS) */
} TasksView;

/* The task manager's menu bar: File Close; Program End (as the Delete key). */
static const char *const TASKS_FILE_ITEMS[] = {"Close"};
static const char *const TASKS_PROGRAM_ITEMS[] = {"End"};
static const SxMenuDef TASKS_MENUS[] = {
    {"File", TASKS_FILE_ITEMS, 1},
    {"Program", TASKS_PROGRAM_ITEMS, 1},
};
enum
{
    TASKS_MENU_FILE = 0,
    TASKS_MENU_PROGRAM = 1
};

static TasksView s_tasks_views[SX_WM_MAX_WINDOWS];
static char s_tasks_grid[TASKS_LINES][SX_CONSOLE_COLS];
static int s_tasks_ids[TASKS_LINES];

/* The view of a task manager window, made when there is none. With wm, a slot of a window that
 * is gone is taken again (window ids are never reused); tasks_open passes it, so a slot is
 * there for each task manager opened. */
static TasksView *tasks_view(const SxWm *wm, int window)
{
    TasksView *free_slot = NULL;
    for (size_t i = 0; i < SX_WM_MAX_WINDOWS; i++)
    {
        TasksView *v = &s_tasks_views[i];
        if (v->window == window)
        {
            return v;
        }
        if (free_slot == NULL &&
            (v->window == 0 || (wm != NULL && sx_wm_find((SxWm *)wm, v->window) == NULL)))
        {
            free_slot = v;
        }
    }
    if (free_slot != NULL)
    {
        SDL_zerop(free_slot);
        free_slot->window = window;
        sx_menubar_init(&free_slot->bar, TASKS_MENUS, SDL_arraysize(TASKS_MENUS));
    }
    return free_slot;
}

/* The menu bar of a window the desktop draws itself (task manager, file browser); NULL for
 * any other window. */
static SxMenuBar *window_bar(const SxWm *wm, const SxWindow *win)
{
    if (win == NULL || win->bar_h <= 0)
    {
        return NULL;
    }
    if (win->kind == SX_CONTENT_TASKS)
    {
        TasksView *v = tasks_view(wm, win->id);
        return (v != NULL) ? &v->bar : NULL;
    }
    if (win->kind == SX_CONTENT_FILES)
    {
        return &((FilesWin *)win->content)->bar;
    }
    return NULL;
}

/* Where the MCP window tools count a window's places from: the top left of its content, or of
 * its menu bar when it has one (the bar is above the content, so its places are not below 0). */
static SxRect window_origin(const SxWindow *win)
{
    const SxRect bar = sx_wm_bar_rect(win);
    const SxRect rc = sx_wm_content_rect(win);
    if (bar.w <= 0)
    {
        return rc;
    }
    return (SxRect){bar.x, bar.y, bar.w, (rc.y + rc.h) - bar.y};
}

/* Format the list into s_tasks_grid / s_tasks_ids; the view's top kept inside it. Rows used. */
static int tasks_lines(TasksView *v)
{
    int n = sx_tasks_format_ids(s_tasks, s_login, login_user_name(), &s_tasks_grid[0][0],
                                s_tasks_ids, TASKS_LINES, SX_CONSOLE_COLS);
    n = (n < 0) ? 0 : n;
    if (v != NULL)
    {
        const int most = (n > TASKS_SHOWN) ? n - TASKS_SHOWN : 0;
        v->top = SDL_clamp(v->top, 0, most);
    }
    return n;
}

/* Shown row `row` (0 .. TASKS_SHOWN) of the window as text, without its NUL: a list row with
 * "> " over its first two blanks when it is the chosen entry's, or the last row. */
static void tasks_row(const TasksView *v, int n, int row, char *line)
{
    SDL_memset(line, ' ', SX_CONSOLE_COLS);
    line[SX_CONSOLE_COLS] = '\0';
    if (row == TASKS_SHOWN)
    {
        char text[SX_CONSOLE_COLS + 1];
        if (v->said[0] != '\0')
        {
            (void)snprintf(text, sizeof text, "%s", v->said);
        }
        else
        {
            const int last = SDL_min(n, v->top + TASKS_SHOWN);
            (void)snprintf(text, sizeof text, "Rows %d-%d of %d. Click a program, Delete ends it.",
                           (n > 0) ? v->top + 1 : 0, last, n);
        }
        SDL_memcpy(line, text, SDL_strlen(text));
        return;
    }
    const int at = v->top + row;
    if (at >= n)
    {
        return;
    }
    SDL_memcpy(line, s_tasks_grid[at], SX_CONSOLE_COLS);
    if (v->chosen != 0 && s_tasks_ids[at] == v->chosen)
    {
        line[0] = '>';
    }
}

/* The task manager: the list as 80 x 25 text, grey on dark blue; the chosen entry's rows on a
 * lighter band. */
static void draw_tasks(SDL_Renderer *r, const SxWindow *win)
{
    const SxRect area = sx_wm_content_rect(win);
    const float scale = win->scale;
    TasksView *v = tasks_view(NULL, win->id);
    if (v == NULL)
    {
        return;
    }
    const int n = tasks_lines(v);
    fill(r, area, 10, 20, 40);
    SDL_SetRenderScale(r, scale, scale);
    /* Half a character of margin left and top, so the text does not touch the window's edge. */
    const float ox = ((float)area.x / scale) + (float)TASKS_MARGIN;
    const float oy = ((float)area.y / scale) + (float)TASKS_MARGIN;
    char line[SX_CONSOLE_COLS + 1];
    for (int row = 0; row <= TASKS_SHOWN; row++)
    {
        const int at = v->top + row;
        if (row < TASKS_SHOWN && at < n && v->chosen != 0 && s_tasks_ids[at] == v->chosen)
        {
            const SDL_FRect band = {ox - 2.0f, oy + (float)(row * TASKS_ROW_PX) - 1.0f,
                                    (float)(SX_CONSOLE_COLS * FONT_PX) + 4.0f,
                                    (float)TASKS_ROW_PX};
            SDL_SetRenderDrawColor(r, 40, 70, 120, 255);
            (void)SDL_RenderFillRect(r, &band);
        }
        tasks_row(v, n, row, line);
        SDL_SetRenderDrawColor(r, 210, 210, 210, 255);
        SDL_RenderDebugText(r, ox, oy + (float)(row * TASKS_ROW_PX), line);
    }
    SDL_SetRenderScale(r, 1.0f, 1.0f);
}

/* The shown row under a desktop point of a task manager window; -1 none. */
static int tasks_row_at(const SxWindow *win, int x, int y)
{
    const SxRect rc = sx_wm_content_rect(win);
    if (x < rc.x || x >= rc.x + rc.w || win->scale <= 0.0f)
    {
        return -1;
    }
    const float py = ((float)(y - rc.y) / win->scale) - (float)TASKS_MARGIN + 1.0f;
    const int row = (py < 0.0f) ? -1 : (int)(py / (float)TASKS_ROW_PX);
    return (row >= 0 && row < TASKS_SHOWN) ? row : -1;
}

/* A left click: the entry under it is chosen; a row of no entry chooses none. */
static void tasks_click(const SxWm *wm, const SxWindow *win, int x, int y)
{
    TasksView *v = tasks_view(wm, win->id);
    const int row = tasks_row_at(win, x, y);
    if (v == NULL || row < 0)
    {
        return;
    }
    const int n = tasks_lines(v);
    v->chosen = (v->top + row < n) ? s_tasks_ids[v->top + row] : 0;
    v->said[0] = '\0';
}

/* Scroll the list by rows (negative: up). */
static void tasks_scroll(const SxWm *wm, const SxWindow *win, int rows)
{
    TasksView *v = tasks_view(wm, win->id);
    if (v != NULL)
    {
        v->top += rows;
        (void)tasks_lines(v); /* keeps top inside the list */
    }
}

/* Up / Down: the entry above or below the chosen one (the first when none is), brought into
 * view. */
static void tasks_step(const SxWm *wm, const SxWindow *win, int step)
{
    TasksView *v = tasks_view(wm, win->id);
    if (v == NULL)
    {
        return;
    }
    const int n = tasks_lines(v);
    int at = -1;
    for (int i = 0; i < n && at < 0; i++)
    {
        at = (v->chosen != 0 && s_tasks_ids[i] == v->chosen) ? i : -1;
    }
    int i = (at < 0) ? ((step > 0) ? -1 : n) : at;
    do
    {
        i += step;
    } while (i >= 0 && i < n && (s_tasks_ids[i] == 0 || s_tasks_ids[i] == v->chosen));
    if (i < 0 || i >= n)
    {
        return; /* no entry that way */
    }
    v->chosen = s_tasks_ids[i];
    v->said[0] = '\0';
    v->top = (i < v->top) ? i : (i >= v->top + TASKS_SHOWN) ? i - TASKS_SHOWN + 1 : v->top;
}

/* Delete: end the chosen entry, when it is one this log-in may end; the last row says what was
 * done (or why not). */
static void tasks_end(const SxWm *wm, const SxWindow *win)
{
    TasksView *v = tasks_view(wm, win->id);
    if (v == NULL)
    {
        return;
    }
    if (v->chosen == 0)
    {
        (void)snprintf(v->said, sizeof v->said, "Choose a program first: click its row.");
        return;
    }
    /* A terminal window of this log-in: the program running there ends, the shell stays. */
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *w = &wm->windows[i];
        const Terminal *t = (w->kind == SX_CONTENT_TERMINAL) ? w->content : NULL;
        if (t != NULL && w->session == s_login && t->task_id == v->chosen)
        {
            if (t->session == NULL)
            {
                (void)snprintf(v->said, sizeof v->said, "%s runs no program to end.", w->title);
                return;
            }
            sx_session_abort(t->session);
            (void)snprintf(v->said, sizeof v->said, "%s: its program was told to end.", w->title);
            return;
        }
    }
    /* A program of this log-in (proc.h): stopped as log-out stops it. */
    uint32_t list[SX_TASKS_MAX];
    size_t n = sx_procs_of(s_procs, s_login, list, SX_TASKS_MAX);
    n = SDL_min(n, (size_t)SX_TASKS_MAX);
    for (size_t i = 0; i < n; i++)
    {
        SxProcInfo info;
        if (sx_proc_info(s_procs, list[i], &info) == 0 && info.task_id == v->chosen)
        {
            const int rc = sx_program_stop(s_subsystems, list[i]);
            (void)snprintf(v->said, sizeof v->said, "%s", (rc == 0)
                                                              ? "The program was told to end."
                                                              : "The program has ended already.");
            return;
        }
    }
    (void)snprintf(v->said, sizeof v->said,
                   "Not ended here: only programs of this log-in, not services or system parts.");
}

/* A key on a task manager window with the keyboard. */
static void tasks_key(const SxWm *wm, const SxWindow *win, SDL_Keycode key)
{
    switch (key)
    {
    case SDLK_UP:
        tasks_step(wm, win, -1);
        break;
    case SDLK_DOWN:
        tasks_step(wm, win, 1);
        break;
    case SDLK_PAGEUP:
        tasks_scroll(wm, win, -TASKS_SHOWN);
        break;
    case SDLK_PAGEDOWN:
        tasks_scroll(wm, win, TASKS_SHOWN);
        break;
    case SDLK_DELETE:
        tasks_end(wm, win);
        break;
    default:
        break;
    }
}

/* The scale of a keyboard window as rt_vk_render takes it. */
static int keyboard_percent(float scale)
{
    const int percent = (int)((scale * 100.0f) + 0.5f);
    return SDL_clamp(percent, RT_VK_PERCENT_MIN, RT_VK_PERCENT_MAX);
}

/* The pixels and texture of a keyboard window for the window's scale now; false when there is
 * no memory for them. */
static bool keyboard_pixels(SDL_Renderer *r, KeyboardWin *kw, float scale)
{
    const int percent = keyboard_percent(scale);
    if (percent != kw->percent || kw->pixels == NULL)
    {
        int w = 0;
        int h = 0;
        rt_vk_render_size(percent, &w, &h);
        SDL_free(kw->pixels);
        kw->pixels = SDL_calloc((size_t)w * (size_t)h, sizeof *kw->pixels);
        if (kw->texture != NULL)
        {
            SDL_DestroyTexture(kw->texture);
            kw->texture = NULL;
        }
        kw->percent = percent;
        kw->pix_w = w;
        kw->pix_h = h;
        kw->drawn = false;
    }
    if (kw->pixels != NULL && kw->texture == NULL)
    {
        kw->texture = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                        kw->pix_w, kw->pix_h);
        (void)SDL_SetTextureScaleMode(kw->texture, SDL_SCALEMODE_NEAREST);
        kw->drawn = false;
    }
    return kw->pixels != NULL && kw->texture != NULL;
}

/* A terminal's on-screen keyboard: drawn again when the keyboard's state (SHIFT, CAPS, the key
 * held), a lamp of the terminal, the scale, or the half second of the blinking changed. */
static void draw_keyboard(SDL_Renderer *r, const SxWindow *win)
{
    KeyboardWin *kw = win->content;
    const SxRect area = sx_wm_content_rect(win);
    if (kw->term == NULL || !keyboard_pixels(r, kw, win->scale))
    {
        fill(r, area, 40, 40, 40);
        return;
    }
    const Terminal *t = kw->term;
    const uint32_t now = (uint32_t)SDL_GetTicks();
    if (!kw->drawn || SDL_memcmp(&kw->state, &t->keyboard, sizeof kw->state) != 0 ||
        SDL_memcmp(kw->lamps, t->screen->lamps, sizeof kw->lamps) != 0 ||
        kw->blink != now / 500u)
    {
        const RtSurface surface = {kw->pixels, kw->pix_w, kw->pix_h, (size_t)kw->pix_w * 4u,
                                   RT_PIXEL_ARGB32};
        (void)rt_vk_render(&t->keyboard, t->screen->lamps, kw->percent, now, &surface);
        (void)SDL_UpdateTexture(kw->texture, NULL, kw->pixels, kw->pix_w * 4);
        kw->state = t->keyboard;
        SDL_memcpy(kw->lamps, t->screen->lamps, sizeof kw->lamps);
        kw->blink = now / 500u;
        kw->drawn = true;
    }
    const SDL_FRect dst = {(float)area.x, (float)area.y, (float)area.w, (float)area.h};
    (void)SDL_RenderTexture(r, kw->texture, NULL, &dst);
}

static void draw_window(SDL_Renderer *r, const SxWindow *win, bool front)
{
    fill(r, win->frame, 90, 90, 90); /* border */
    SxRect title = {win->frame.x + SX_WM_BORDER, win->frame.y + SX_WM_BORDER,
                    win->frame.w - (2 * SX_WM_BORDER), SX_WM_TITLE_H};
    if (sx_wm_has_system_band(win))
    {
        /* the system band: the system's own questions, and the windows of a program that
         * changes the whole system (sx_wm_set_system_band); no other program window has it */
        fill(r, title, front ? SX_WM_BAND_R : 110, front ? SX_WM_BAND_G : 70, front ? SX_WM_BAND_B : 40);
    }
    else if (front)
    {
        fill(r, title, 30, 70, 150);
    }
    else
    {
        fill(r, title, 70, 70, 80);
    }
    text(r, title.x + 6, title.y + ((SX_WM_TITLE_H - 8) / 2), win->title);
    SxRect box = sx_wm_box_rect(win, SX_HIT_MINIMIZE);
    if (box.w > 0)
    {
        fill(r, box, 80, 80, 100);
        text(r, box.x + 3, box.y + 3, "_");
    }
    box = sx_wm_box_rect(win, SX_HIT_MAXIMIZE);
    if (box.w > 0)
    {
        fill(r, box, 80, 80, 100);
        text(r, box.x + 3, box.y + 3, win->maximized ? "=" : "#");
    }
    box = sx_wm_box_rect(win, SX_HIT_CLOSE);
    if (box.w > 0)
    {
        fill(r, box, 170, 40, 40);
        text(r, box.x + 3, box.y + 3, "x");
    }
    box = sx_wm_box_rect(win, SX_HIT_KEYBOARD);
    if (box.w > 0)
    {
        fill(r, box, 80, 80, 100);
        text(r, box.x + 3, box.y + 3, "K");
    }
    box = sx_wm_box_rect(win, SX_HIT_WINDOW_MENU);
    if (box.w > 0)
    {
        fill(r, box, 80, 80, 100);
        text(r, box.x + 3, box.y + 3, "T"); /* the Terminal menu */
    }
    if (win->kind == SX_CONTENT_TASKS)
    {
        draw_tasks(r, win);
    }
    else if (win->kind == SX_CONTENT_PROGRAM)
    {
        sx_win_draw(r, s_win, (uint32_t)(uintptr_t)win->content, sx_wm_content_rect(win));
    }
    else if (win->kind == SX_CONTENT_FILES)
    {
        sx_files_draw(r, ((const FilesWin *)win->content)->files, sx_wm_content_rect(win));
    }
    else if (win->kind == SX_CONTENT_KEYBOARD)
    {
        draw_keyboard(r, win);
    }
    else if (win->kind == SX_CONTENT_TERMINAL)
    {
        SxRect inner = {win->frame.x + SX_WM_BORDER, win->frame.y + SX_WM_BORDER + SX_WM_TITLE_H,
                        win->frame.w - (2 * SX_WM_BORDER),
                        win->frame.h - SX_WM_TITLE_H - (2 * SX_WM_BORDER)};
        fill(r, inner, 0, 0, 0); /* a maximised terminal is centred on black */
        draw_terminal(r, sx_wm_content_rect(win), (Terminal *)win->content, front);
    }
    /* The menu bar last: an open menu lies over the contents. */
    const SxMenuBar *bar = window_bar(NULL, win);
    if (bar != NULL)
    {
        sx_menubar_draw(r, bar, sx_wm_bar_rect(win));
    }
}

/* The open window menu: a row per item, "*" before the current choice, greyed rows dim. */
static void draw_popup(SDL_Renderer *r, const SxWm *wm)
{
    if (!wm->popup_open)
    {
        return;
    }
    fill(r, sx_wm_popup_rect(wm), 55, 55, 65);
    for (size_t i = 0; i < wm->popup_count; i++)
    {
        const SxRect row = sx_wm_popup_item_rect(wm, i);
        if (wm->popup_checked[i])
        {
            text(r, row.x + 6, row.y + 8, "*");
        }
        if (wm->popup_greyed[i])
        {
            SDL_SetRenderDrawColor(r, 130, 130, 140, 255);
            SDL_RenderDebugText(r, (float)(row.x + 18), (float)(row.y + 8), wm->popup_items[i]);
        }
        else
        {
            text(r, row.x + 18, row.y + 8, wm->popup_items[i]);
        }
    }
}

/* The windows on the desktop, for the About text (sysinfo.h), which is made on other threads:
 * set by draw_taskbar from the window manager, read with SDL_GetAtomicInt. */
static SDL_AtomicInt s_window_count;

static void draw_taskbar(SDL_Renderer *r, SxWm *wm)
{
    const uint32_t bar = DESKTOP_TASKBAR;
    const SxRect bar_rect = sx_wm_taskbar_rect(wm);
    fill(r, bar_rect, (Uint8)((bar >> 16) & 0xFFu), (Uint8)((bar >> 8) & 0xFFu),
         (Uint8)(bar & 0xFFu));
    (void)SDL_SetAtomicInt(&s_window_count, (int)wm->count);
    /* The version and the build time at the far right (build_info.h), 8 pixels a character
     * (SDL_RenderDebugText); the task buttons are drawn after it. */
    char version[160];
    sx_sysinfo_short(version, sizeof version);
    text(r, bar_rect.x + bar_rect.w - 8 - ((int)strlen(version) * 8),
         bar_rect.y + ((bar_rect.h - 8) / 2), version);
    SxRect nb = sx_wm_new_button_rect(wm);
    fill(r, nb, 60, 110, 60);
    text(r, nb.x + 8, nb.y + ((nb.h - 8) / 2), "Start");
    if (wm->menu_open)
    {
        SxRect m = sx_wm_menu_rect(wm);
        fill(r, m, 55, 55, 65);
        for (size_t i = 0; i < wm->menu_count; i++)
        {
            const SxRect row = sx_wm_menu_item_rect(wm, i);
            text(r, row.x + 10, row.y + 8, wm->menu_items[i]);
            if (wm->menu_line[i])
            {
                const SxRect line = {m.x + 6, row.y - (SX_WM_MENU_LINE_H / 2) - 1, m.w - 12, 1};
                fill(r, line, 120, 120, 135);
            }
        }
    }
    const SxWindow *front = sx_wm_focused(wm);
    for (size_t n = 0; n < wm->count; n++)
    {
        const SxWindow *w = sx_wm_task_window(wm, n);
        if (w == NULL)
        {
            break; /* hidden windows have no button */
        }
        SxRect b = sx_wm_task_button_rect(wm, n);
        if (w == front)
        {
            fill(r, b, 30, 70, 150);
        }
        else if (w->minimized)
        {
            fill(r, b, 50, 50, 58);
        }
        else
        {
            fill(r, b, 70, 70, 80);
        }
        text(r, b.x + 8, b.y + ((b.h - 8) / 2), w->title);
    }
}

/* True when the frame carries our own pointer (pointer.h); set once at start. */
static bool s_own_pointer;

/* Our own pointer at the mouse, the last thing in the frame; nothing with the system one. */
static void draw_pointer(SDL_Renderer *r)
{
    if (s_own_pointer)
    {
        float x = 0.0f;
        float y = 0.0f;
        (void)SDL_GetMouseState(&x, &y);
        sx_pointer_draw(r, x, y);
    }
}

/* One frame into the renderer, not yet presented. pointer: our own pointer is drawn (never in
 * the user guide's pictures, which show the desktop without the mouse). */
static void draw_frame(SDL_Renderer *r, SxWm *wm, bool blink, bool pointer)
{
    if (page_is_shown())
    {
        sx_page_draw(r, &s_page, wm->desk_w, wm->desk_h, blink);
        if (pointer)
        {
            draw_pointer(r);
        }
        return;
    }
    const uint32_t back = DESKTOP_BACKDROP;
    SDL_SetRenderDrawColor(r, (Uint8)((back >> 16) & 0xFFu), (Uint8)((back >> 8) & 0xFFu),
                           (Uint8)(back & 0xFFu), 255);
    SDL_RenderClear(r);
    const SxWindow *front = sx_wm_focused(wm);
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *win = &wm->windows[i];
        if (sx_wm_is_shown(wm, win) && !(wm->locked && win->unlocked))
        {
            draw_window(r, win, win == front);
        }
    }
    draw_taskbar(r, wm);
    draw_popup(r, wm);
    if (wm->locked)
    {
        /* a log-out waits: grey over everything but the windows it waits on */
        const SDL_FRect all = {0.0f, 0.0f, (float)wm->desk_w, (float)wm->desk_h};
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, 128, 128, 128, 160);
        SDL_RenderFillRect(r, &all);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
        for (size_t i = 0; i < wm->count; i++)
        {
            const SxWindow *win = &wm->windows[i];
            if (sx_wm_is_shown(wm, win) && win->unlocked)
            {
                draw_window(r, win, win == front);
            }
        }
    }
    if (pointer)
    {
        draw_pointer(r);
    }
}

static void draw(SDL_Renderer *r, SxWm *wm, bool blink)
{
    draw_frame(r, wm, blink, true);
    SDL_RenderPresent(r);
}

/* The end of a keyboard window's contents; its terminal no longer has one. */
static void keyboard_free(KeyboardWin *kw)
{
    if (kw == NULL)
    {
        return;
    }
    if (kw->term != NULL)
    {
        kw->term->keyboard_window = 0;
        kw->term->keyboard.held = 0;
    }
    if (kw->texture != NULL)
    {
        SDL_DestroyTexture(kw->texture);
    }
    SDL_free(kw->pixels);
    SDL_free(kw);
}

/* A terminal ends: its keyboard window is hidden at once and closed by keyboards_sync. It is not
 * closed here, since the callers walk the window list while they close windows. */
static void keyboard_orphan(SxWm *wm, Terminal *t)
{
    SxWindow *kwin = (t != NULL) ? sx_wm_find(wm, t->keyboard_window) : NULL;
    if (kwin != NULL && kwin->kind == SX_CONTENT_KEYBOARD)
    {
        ((KeyboardWin *)kwin->content)->term = NULL;
        (void)sx_wm_set_hidden(wm, kwin->id, true);
    }
    if (t != NULL)
    {
        t->keyboard_window = 0;
    }
}

/* Close a window and stop what runs in it. */
static void close_window(SxWm *wm, int id)
{
    SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return;
    }
    Terminal *t = (win->kind == SX_CONTENT_TERMINAL) ? (Terminal *)win->content : NULL;
    FilesWin *fw = (win->kind == SX_CONTENT_FILES) ? (FilesWin *)win->content : NULL;
    KeyboardWin *kw = (win->kind == SX_CONTENT_KEYBOARD) ? (KeyboardWin *)win->content : NULL;
    (void)sx_wm_close(wm, id);
    keyboard_orphan(wm, t);
    terminal_end(t);
    keyboard_free(kw);
    if (fw != NULL)
    {
        (void)sx_program_closed(s_subsystems, fw->number); /* started by this window: it is there */
        SDL_free(fw);
    }
}

/* ---- desktop work asked for from other threads (the MCP server) ----
 * The window manager belongs to this (UI) thread. Another thread puts a request on the queue,
 * wakes the event loop with an SDL event and waits; the loop runs the queue each round. When
 * the loop ends the queue is closed and every waiting request gets -1, so no caller waits for
 * a loop that no longer runs. */

typedef enum
{
    UI_OPEN_TERMINAL,
    UI_CLOSE_TERMINAL,
    UI_QUIT,
    UI_LOCK,
    UI_LOGIN,
    UI_LOGOUT,
    UI_SHUTDOWN,       /* session: the one whose user may */
    UI_SHUTDOWN_ANSWER, /* to a shutdown that asks */
    UI_SERVICE,         /* a service: user the action ("start", "stop"), name, answer */
    UI_VM,              /* the VM manager: user the action, name the machine, answer the text */
    UI_SCREENSHOT,      /* a picture: name the PNG file's path, answer the window title or "" */
    UI_MENU_OPEN,       /* a start menu row: name its label */
    UI_WINDOW_LIST,     /* the shown windows into out */
    UI_WINDOW_PLACE,    /* a window by its title (name): frame to place[0..3], x y w h */
    UI_WINDOW_ACT,      /* a desktop tool on a window (window_act): user the action, name the
                         * window, answer the text, keys/key_count, place[] x y clicks button */
    UI_EMULATION,       /* a terminal's emulation: number the terminal, name the emulation
                         * ("" or NULL: only tell which it is) */
    UI_CONSOLE_LOGIN    /* "Log in on console" for terminal window number */
} UiKind;

typedef struct UiRequest
{
    UiKind kind;
    int number;
    uint32_t session; /* UI_SHUTDOWN */
    const char *user; /* UI_LOGIN; UI_LOGOUT, UI_SHUTDOWN: the answer, "" none */
    const char *name;   /* UI_SERVICE: the service */
    const char *answer; /* UI_SERVICE: "stop", "cancel", "" none */
    int place[4];     /* UI_WINDOW_PLACE: x, y, w, h of the frame, desktop pixels */
    const char *const *keys; /* UI_WINDOW_ACT: key names, sent after the text */
    size_t key_count;
    char *out;        /* gets the answer, or why it was refused; NULL: none */
    size_t outn;
    int result;
    bool done;
    struct UiRequest *next;
} UiRequest;

static SDL_Mutex *s_ui_lock;
static SDL_Condition *s_ui_done;
static UiRequest *s_ui_queue;
static bool s_ui_closed;
static Uint32 s_ui_event;  /* the SDL event type that wakes the loop */
static bool s_quit;        /* UI thread only: a quit was asked for */

/* Any thread: the loop makes a round. */
static void wake_loop(void)
{
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = s_ui_event;
    (void)SDL_PushEvent(&ev);
}

/* The window service's wake (sx_win_set_wake): a 175B call changed what may be shown. */
static void wake_loop_for_win(void *context)
{
    (void)context;
    wake_loop();
}

static int ui_send(UiRequest *request)
{
    UiRequest *r = request;
    r->result = -1;
    SDL_LockMutex(s_ui_lock);
    if (s_ui_closed)
    {
        SDL_UnlockMutex(s_ui_lock);
        return -1;
    }
    UiRequest **tail = &s_ui_queue;
    while (*tail != NULL)
    {
        tail = &(*tail)->next;
    }
    *tail = r;
    SDL_UnlockMutex(s_ui_lock);
    wake_loop();
    SDL_LockMutex(s_ui_lock);
    while (!r->done)
    {
        SDL_WaitCondition(s_ui_done, s_ui_lock);
    }
    SDL_UnlockMutex(s_ui_lock);
    return r->result;
}

static int ui_call(UiKind kind, int number)
{
    UiRequest r = {.kind = kind, .number = number};
    return ui_send(&r);
}

/* ---- log in and lock (src/docs/plan-sessions.md sections 2 and 5) ---- */

/* Take what was typed out of memory. */
static void page_wipe(void)
{
    for (int i = 0; i < SX_PAGE_FIELDS_MAX; i++)
    {
        sx_password_wipe(s_page.fields[i].text, sizeof s_page.fields[i].text);
    }
}

/* Show the form for a new password. */
static void page_show_password(PageMode mode, const char *heading)
{
    s_page_mode = mode;
    s_mouse_window = -1;
    page_wipe();
    sx_page_init(&s_page, heading);
    if (mode == PAGE_CHANGE)
    {
        (void)sx_page_add_field(&s_page, "Old", true);
    }
    (void)sx_page_add_field(&s_page, "New", true);
    (void)sx_page_add_field(&s_page, "Again", true);
    (void)sx_page_add_button(&s_page, "Change");
    (void)sx_page_add_button(&s_page, "Cancel");
}

/* A lock or a desktop user switch ends a console log-in (owner decision 2026-12-11: the next
 * desktop user never sees or uses it): a console window whose "Log in on console" was chosen is
 * closed, so its SINTRAN session on terminal 1 ends (logged out, a program there stopped) and
 * terminal 1 is free. The screen stays in s_console1 for the next Console window. A console window
 * that is only the log stays; it is hidden with the rest of the user's windows. */
static void console_logout(SxWm *wm)
{
    const int id = console_window(wm);
    const SxWindow *win = (id >= 0) ? sx_wm_find(wm, id) : NULL;
    if (win != NULL && ((const Terminal *)win->content)->shell != NULL)
    {
        close_window(wm, id);
    }
}

/* Show the log-in page: its heading and fields, and the users whose session is locked. */
static void page_show(SxWm *wm)
{
    console_logout(wm);
    s_login = 0;
    sx_wm_show_session(wm, 0);
    menu_up(wm);
    s_mouse_window = -1;
    s_page_mode = PAGE_LOGIN;
    page_wipe();
    sx_page_init(&s_page, "sintranx");
    (void)sx_page_add_field(&s_page, "User", false);
    (void)sx_page_add_field(&s_page, "Password", true);
    (void)sx_page_add_button(&s_page, "Log in");
    (void)sx_page_add_button(&s_page, "Shutdown");
    SxLoginInfo list[SX_LOGINS_MAX];
    const size_t n = sx_logins_list(s_logins, list, SX_LOGINS_MAX);
    for (size_t i = 0; i < n && s_page.locked_count < SX_PAGE_NAMES_MAX; i++)
    {
        if (list[i].kind == SX_LOGIN_DESKTOP && list[i].state == SX_LOGIN_LOCKED)
        {
            (void)snprintf(s_page.locked[s_page.locked_count], sizeof s_page.locked[0], "%s",
                           list[i].user);
            s_page.locked_count++;
        }
    }
}

/* A user name as SINTRAN has it: capitals. */
static void capitals(char *out, size_t outn, const char *user)
{
    (void)snprintf(out, outn, "%s", user);
    for (char *p = out; *p != '\0'; p++)
    {
        *p = (char)SDL_toupper((unsigned char)*p);
    }
}

/* The desktop for a user who may log in: the locked session of his, or a new one with a
 * terminal. Returns 0; -1 when refused (why says why). */
/* The desktop user's keyboard file into s_user_keys, and its keys and language into each of the
 * user's terminal windows. A refused file is named in the log; the library's keys are used. */
static void user_keys_read(SxWm *wm)
{
    char why[256] = "";
    sx_keyboard_user_defaults(&s_user_keys);
    if (s_runner != NULL && s_login != 0 &&
        sx_keyboard_user_load(sx_runner_kernel(s_runner), login_user_name(), &s_user_keys, why,
                              sizeof why) != 0)
    {
        SDL_Log("keyboard keys of %s: the defaults: %s", login_user_name(), why);
        sx_keyboard_user_defaults(&s_user_keys);
    }
    const RtLanguage language = s_user_keys.has_language ? s_user_keys.language : s_language;
    for (size_t i = 0; wm != NULL && i < wm->count; i++)
    {
        const SxWindow *win = &wm->windows[i];
        if (win->kind == SX_CONTENT_TERMINAL && win->session == s_login)
        {
            Terminal *t = win->content;
            t->keyboard.language = language;
            sx_console_set_language(t->con, language);
            sx_console_set_keymap(t->con, &s_user_keys.keys);
            t->look = s_user_keys;
        }
    }
}

/* SxKeysHost.changed, on the Keyboard keys window's thread: the UI thread reads the file again
 * at its next frame (win_sync). */
static void user_keys_changed(void *ctx, const char *user)
{
    (void)ctx;
    (void)user;
    SDL_SetAtomicInt(&s_keys_changed, 1);
}

static int desktop_enter(SxWm *wm, int *next_number, const char *user, char *why, size_t whyn)
{
    if (s_shutdown.phase >= SHUTDOWN_ENDING)
    {
        (void)snprintf(why, whyn, "sintranx is shutting down");
        return -1;
    }
    if (s_login != 0)
    {
        (void)snprintf(why, whyn, "%s is logged in on the desktop", login_user_name());
        return -1;
    }
    if (s_runner == NULL)
    {
        (void)snprintf(why, whyn, "the SINTRAN core did not start, so nobody can log in");
        return -1;
    }
    char name[SX_PAGE_TEXT_MAX + 1];
    capitals(name, sizeof name, user);
    if (sx_runner_check_user(s_runner, name, why, whyn) != 0)
    {
        return -1;
    }
    const uint32_t locked = sx_login_locked_of(s_logins, name);
    if (locked != 0)
    {
        s_login = (sx_login_unlock(s_logins, locked) == 0) ? locked : 0;
    }
    else
    {
        s_login = sx_login_start(s_logins, name, SX_LOGIN_DESKTOP, why, whyn);
    }
    if (s_login == 0)
    {
        return -1;
    }
    s_page_mode = PAGE_LOGIN;
    page_wipe();
    user_keys_read(wm);
    sx_wm_show_session(wm, s_login);
    menu_up(wm); /* SYSTEM has rows the others do not */
    if (locked == 0 && terminal_open(wm, *next_number) != NULL)
    {
        (*next_number)++;
    }
    return 0;
}

static int desktop_lock(SxWm *wm, char *why, size_t whyn)
{
    if (s_login == 0 || sx_login_lock(s_logins, s_login) != 0)
    {
        (void)snprintf(why, whyn, "nobody is logged in on the desktop");
        return -1;
    }
    page_show(wm);
    return 0;
}

/* ---- password checks (plan-sessions.md section 8) ----
 * A check takes the time of a slow hash, and after a wrong text some seconds more, so it is made
 * on a thread of its own (the page's) or on the MCP server's, one at a time. */

#define WRONG_WAIT_MAX 10 /* seconds */

static SDL_Mutex *s_check_lock;
static int s_wrong; /* wrong tries in a row; under s_check_lock */

/* Wait, or until the desktop ends. */
static void check_wait(int seconds)
{
    const Uint64 end = SDL_GetTicks() + ((Uint64)seconds * 1000u);
    SDL_LockMutex(s_ui_lock);
    while (!s_ui_closed && SDL_GetTicks() < end)
    {
        (void)SDL_WaitConditionTimeout(s_ui_done, s_ui_lock, (Sint32)(end - SDL_GetTicks()));
    }
    SDL_UnlockMutex(s_ui_lock);
}

static bool may_enter(SxPasswordAnswer a)
{
    return a == SX_PASSWORD_RIGHT || a == SX_PASSWORD_NONE;
}

/* Check a password; a wrong one is answered later, 1 second more each time in a row. */
static SxPasswordAnswer check_password(const char *user, const char *text)
{
    SDL_LockMutex(s_check_lock);
    const SxPasswordAnswer a = sx_password_check(s_runner, user, text);
    const bool wrong = a == SX_PASSWORD_WRONG || a == SX_PASSWORD_NO_USER;
    if (may_enter(a) || a == SX_PASSWORD_WORD_ONLY)
    {
        s_wrong = 0;
    }
    if (wrong)
    {
        s_wrong += (s_wrong < WRONG_WAIT_MAX) ? 1 : 0;
        check_wait(s_wrong);
    }
    SDL_UnlockMutex(s_check_lock);
    return a;
}

/* What a refused log-in says; the same for a wrong name and a wrong password. */
static const char *refused_text(SxPasswordAnswer a)
{
    switch (a)
    {
    case SX_PASSWORD_WRONG:
    case SX_PASSWORD_NO_USER:
        return "Wrong user or password.";
    case SX_PASSWORD_WORD_ONLY:
        return "The user must choose a password on the log-in page first.";
    default:
        return "The password could not be checked: see the log.";
    }
}

/* What the page's thread is doing. The texts are wiped as soon as they are used. */
static struct
{
    SDL_Thread *thread; /* NULL: nothing */
    SDL_AtomicInt done;
    PageMode mode;
    char user[SX_PAGE_TEXT_MAX + 1];
    char old[SX_PAGE_TEXT_MAX + 1]; /* the typed password; kept while the user must choose one */
    char text[SX_PAGE_TEXT_MAX + 1];
    SxPasswordAnswer answer;
    bool admin; /* for a shutdown */
    int rc; /* the change */
    char why[SX_PAGE_LINE_MAX + 1];
} s_check;

static int SDLCALL check_thread(void *arg)
{
    (void)arg;
    if (s_check.mode == PAGE_LOGIN || s_check.mode == PAGE_SHUTDOWN)
    {
        s_check.answer = check_password(s_check.user, s_check.old);
        /* Who may is told only to who knows the password. */
        s_check.admin = s_check.mode == PAGE_SHUTDOWN && may_enter(s_check.answer) &&
                        sx_admin(s_runner, s_check.user);
    }
    else
    {
        s_check.rc = sx_password_change(s_runner, s_check.user, s_check.old, s_check.text,
                                        s_check.why, sizeof s_check.why);
    }
    sx_password_wipe(s_check.text, sizeof s_check.text);
    SDL_SetAtomicInt(&s_check.done, 1);
    wake_loop();
    return 0;
}

static void check_start(void)
{
    s_check.mode = s_page_mode;
    s_check.rc = -1;
    s_check.why[0] = '\0';
    SDL_SetAtomicInt(&s_check.done, 0);
    s_page.busy = true;
    sx_page_set_error(&s_page, "");
    s_check.thread = SDL_CreateThread(check_thread, "password", NULL);
    if (s_check.thread == NULL)
    {
        s_page.busy = false;
        sx_page_set_error(&s_page, "The password could not be checked: no thread.");
    }
}

/* The page's thread has ended with a log-in check. */
static void login_checked(SxWm *wm, int *next_number)
{
    char why[256] = "";
    if (s_check.answer == SX_PASSWORD_WORD_ONLY)
    {
        page_show_password(PAGE_CHOOSE, "Choose a password");
        (void)snprintf(s_page.notes[0], sizeof s_page.notes[0],
                       "The password is known by its SINTRAN word only.");
        return; /* s_check.old is needed for the change */
    }
    if (!may_enter(s_check.answer))
    {
        (void)snprintf(why, sizeof why, "%s", refused_text(s_check.answer));
    }
    else if (desktop_enter(wm, next_number, s_check.user, why, sizeof why) == 0)
    {
        return;
    }
    sx_page_wipe(&s_page, 1);
    sx_page_set_error(&s_page, why);
    sx_page_set_focus(&s_page, 1);
}

static void shutdown_begin(SxWm *wm);

/* The page's thread has ended with the check of who wants a shutdown. */
static void shutdown_checked(SxWm *wm)
{
    char why[256] = "";
    if (may_enter(s_check.answer) && s_check.admin)
    {
        shutdown_begin(wm);
        return;
    }
    if (may_enter(s_check.answer))
    {
        (void)snprintf(why, sizeof why, SX_NOTICE_NOT_ADMIN, s_check.user);
    }
    else
    {
        (void)snprintf(why, sizeof why, "%s", refused_text(s_check.answer));
    }
    sx_page_wipe(&s_page, 1);
    sx_page_set_error(&s_page, why);
    sx_page_set_focus(&s_page, 1);
}

/* Once a frame: the page's thread, when it has ended. */
static void check_tick(SxWm *wm, int *next_number)
{
    if (s_check.thread == NULL || SDL_GetAtomicInt(&s_check.done) == 0)
    {
        return;
    }
    SDL_WaitThread(s_check.thread, NULL);
    s_check.thread = NULL;
    s_page.busy = false;
    const bool late = !page_is_shown() || s_page_mode != s_check.mode; /* MCP was faster */
    if (!late && s_check.mode == PAGE_LOGIN)
    {
        login_checked(wm, next_number);
    }
    else if (!late && s_check.mode == PAGE_SHUTDOWN)
    {
        shutdown_checked(wm);
    }
    else if (!late && s_check.rc != 0)
    {
        sx_page_set_error(&s_page, s_check.why);
    }
    else if (!late && s_check.mode == PAGE_CHANGE)
    {
        s_page_mode = PAGE_LOGIN; /* the desktop again */
        page_wipe();
    }
    else if (!late)
    {
        char why[256] = "";
        page_show(wm);
        if (desktop_enter(wm, next_number, s_check.user, why, sizeof why) != 0)
        {
            sx_page_set_error(&s_page, why);
        }
    }
    if (s_page_mode != PAGE_CHOOSE)
    {
        sx_password_wipe(s_check.old, sizeof s_check.old);
    }
}

/* A button of the form for a new password. */
static void password_press(SxWm *wm, int button)
{
    if (button != 0)
    {
        sx_password_wipe(s_check.old, sizeof s_check.old);
        if (s_page_mode == PAGE_CHANGE)
        {
            s_page_mode = PAGE_LOGIN;
            page_wipe();
        }
        else
        {
            page_show(wm);
        }
        return;
    }
    const int first = (s_page_mode == PAGE_CHANGE) ? 1 : 0;
    const char *text = s_page.fields[first].text;
    if (SDL_strcmp(text, s_page.fields[first + 1].text) != 0)
    {
        sx_page_set_error(&s_page, "The new password was not typed the same way twice.");
        return;
    }
    if (s_page_mode == PAGE_CHOOSE && text[0] == '\0')
    {
        sx_page_set_error(&s_page, "Choose a password.");
        return;
    }
    if (s_page_mode == PAGE_CHANGE)
    {
        (void)snprintf(s_check.user, sizeof s_check.user, "%s", login_user_name());
        (void)snprintf(s_check.old, sizeof s_check.old, "%s", s_page.fields[0].text);
    }
    (void)snprintf(s_check.text, sizeof s_check.text, "%s", text);
    check_start();
}

/* ---- log out (plan-sessions.md section 3) ---- */

#define LOGOUT_SLOW_MS 10000 /* what has not ended by then is named */
#define LOGOUT_NAMES   512

/* A log-out that waits for programs to close or for an answer; session 0: none. */
static struct
{
    uint32_t session;
    uint32_t box; /* the question's program number, 0 not yet */
    Uint64 ask_at;
    SxLogoutAsked asked;
    SDL_AtomicInt answer; /* SX_QUESTION_ */
} s_logout;

/* Sessions that are ending: since when, and whether the log has named what is left. */
static struct
{
    uint32_t session;
    Uint64 since;
    bool told;
} s_ending[SX_LOGINS_MAX];

static void logout_forget(void)
{
    if (s_logout.box != 0)
    {
        (void)sx_program_stop(s_subsystems, s_logout.box); /* -1: answered, so it has ended */
    }
    s_logout.session = 0;
    s_logout.box = 0;
    SDL_SetAtomicInt(&s_logout.answer, SX_QUESTION_OPEN);
}

/* End a desktop session: nothing starts in it any more, its terminals and windows go, its programs
 * are told to end. */
static void session_end(SxWm *wm, uint32_t session)
{
    (void)sx_login_set_ending(s_logins, session);
    for (size_t i = 0; i < SX_LOGINS_MAX; i++)
    {
        if (s_ending[i].session == 0)
        {
            s_ending[i].session = session;
            s_ending[i].since = SDL_GetTicks();
            s_ending[i].told = false;
            break;
        }
    }
    for (size_t i = wm->count; i > 0; i--)
    {
        const SxWindow *win = &wm->windows[i - 1];
        if (win->session == session && win->kind != SX_CONTENT_PROGRAM)
        {
            close_window(wm, win->id);
        }
    }
    sx_logout_stop(s_subsystems, s_procs, session);
}

/* The log-out itself; the page shows. */
static void logout_go(SxWm *wm)
{
    logout_forget();
    session_end(wm, s_login);
    page_show(wm);
}

static void shutdown_forget(SxWm *wm);

static void logout_begin(SxWm *wm)
{
    char names[LOGOUT_NAMES];
    if (s_login == 0 || s_logout.session == s_login)
    {
        return;
    }
    shutdown_forget(wm);
    logout_forget();
    if (sx_logout_left(s_subsystems, s_procs, s_login, 0, names, sizeof names) == 0)
    {
        logout_go(wm);
        return;
    }
    s_logout.session = s_login;
    s_logout.ask_at = SDL_GetTicks() + SX_LOGOUT_ANSWER_MS;
    SDL_zero(s_logout.asked);
    sx_logout_ask(wm, s_win, s_login, &s_logout.asked);
}

/* Once a frame: a log-out that waits. */
static void logout_tick(SxWm *wm)
{
    if (s_logout.session == 0)
    {
        return;
    }
    if (s_logout.session != s_login)
    {
        logout_forget(); /* locked meanwhile */
        return;
    }
    if (s_logout.box == 0)
    {
        sx_logout_ask(wm, s_win, s_login, &s_logout.asked);
    }
    char names[LOGOUT_NAMES];
    const size_t left = sx_logout_left(s_subsystems, s_procs, s_login, s_logout.box, names,
                                       sizeof names);
    const SxAskSeen seen = {.now = SDL_GetTicks(),
                            .left = left,
                            .answer = SDL_GetAtomicInt(&s_logout.answer),
                            .box_open = sx_logout_box_open(wm, s_login),
                            .refused = sx_logout_refused(s_win, &s_logout.asked),
                            .shown = s_logout.box != 0};
    const SxAskStep step = sx_ask_step(&s_logout.ask_at, &seen);
    if (step == SX_ASK_GO)
    {
        logout_go(wm);
    }
    else if (step == SX_ASK_CANCEL)
    {
        logout_forget(); /* Cancel in the system's question or in a program's own */
    }
    else if (step == SX_ASK_SHOW)
    {
        char text[LOGOUT_NAMES + 64];
        char why[256] = "";
        (void)snprintf(text, sizeof text, "Still running: %s. Unsaved text in them is lost.", names);
        const SxProgramWhere where = {.user = login_user_name(), .session = s_login};
        s_logout.box = sx_program_start(s_subsystems, &where, sx_logout_question_program()->name,
                                        text, why, sizeof why);
        if (s_logout.box == 0)
        {
            SDL_Log("log out: %s", why);
            logout_forget();
        }
    }
}

static bool shutdown_waits(void);
static uint32_t shutdown_box(void);

/* Once a frame: while a log-out or a shutdown waits the desktop is locked; only the questions it
 * waits on and their programs' windows react (a shutdown follows the log-out's rules, owner
 * 2026-12-03). */
static void logout_lock(SxWm *wm)
{
    const bool logout = s_logout.session != 0 && s_logout.session == s_login;
    const bool waiting = logout || shutdown_waits();
    if (!waiting)
    {
        if (wm->locked)
        {
            sx_wm_set_locked(wm, false);
        }
        return;
    }
    if (!wm->locked)
    {
        sx_wm_set_locked(wm, true);
    }
    sx_logout_unlock(wm, s_win, s_login, logout ? s_logout.box : shutdown_box());
}

/* Once a frame: sessions that are ending. Their programs are told again (one may have been
 * starting), and the session is removed when nothing is in it. */
static void logout_reap(void)
{
    s_page.notes[SX_PAGE_NOTES_MAX - 1][0] = '\0';
    for (size_t i = 0; i < SX_LOGINS_MAX; i++)
    {
        const uint32_t session = s_ending[i].session;
        SxLoginInfo info;
        if (session == 0)
        {
            continue;
        }
        sx_logout_stop(s_subsystems, s_procs, session);
        if (sx_login_end(s_logins, session) == 0 || sx_login_info(s_logins, session, &info) != 0)
        {
            s_ending[i].session = 0;
            continue;
        }
        if (SDL_GetTicks() - s_ending[i].since < LOGOUT_SLOW_MS)
        {
            continue;
        }
        char names[LOGOUT_NAMES];
        const bool none = sx_logout_left(s_subsystems, s_procs, session, 0, names, sizeof names) == 0;
        (void)snprintf(s_page.notes[SX_PAGE_NOTES_MAX - 1], sizeof s_page.notes[0],
                       "Not ended yet, log-out of %s: %.36s", info.user, none ? "a terminal" : names);
        if (!s_ending[i].told)
        {
            s_ending[i].told = true;
            SDL_Log("%s", s_page.notes[SX_PAGE_NOTES_MAX - 1]);
        }
    }
}

/* Log out, with an answer to the question when one is given ("anyway", "cancel"). */
static int desktop_logout(SxWm *wm, const char *answer, char *why, size_t whyn)
{
    if (s_login == 0)
    {
        (void)snprintf(why, whyn, "nobody is logged in on the desktop");
        return -1;
    }
    if (SDL_strcmp(answer, "cancel") == 0)
    {
        const bool waiting = s_logout.session != 0;
        logout_forget();
        (void)snprintf(why, whyn, waiting ? "not logged out" : "no log-out is waiting");
        return waiting ? 0 : -1;
    }
    logout_begin(wm);
    if (s_login != 0 && SDL_strcmp(answer, "anyway") == 0)
    {
        logout_go(wm);
    }
    if (s_login == 0)
    {
        (void)snprintf(why, whyn, "logged out");
        return 0;
    }
    char names[LOGOUT_NAMES];
    (void)sx_logout_left(s_subsystems, s_procs, s_login, s_logout.box, names, sizeof names);
    (void)snprintf(why, whyn, "asking: %s", names);
    return 0;
}

/* ---- shutdown (plan-sessions.md section 4) ---- */

#define SHUTDOWN_LIMIT_MS 10000 /* the sessions; after them the programs of no session */
#define SSH_FAREWELL      "\r\nsintranx is shutting down.\r\n"

/* Give up a shutdown that is asking. */
static void shutdown_forget(SxWm *wm)
{
    if (s_shutdown.phase != SHUTDOWN_ASKING)
    {
        return;
    }
    if (s_shutdown.box != 0)
    {
        (void)sx_program_stop(s_subsystems, s_shutdown.box); /* -1: answered, so it has ended */
    }
    s_shutdown.phase = SHUTDOWN_NONE;
    s_shutdown.box = 0;
    SDL_SetAtomicInt(&s_shutdown.answer, SX_QUESTION_OPEN);
    if (s_login == 0 && s_page_mode == PAGE_ASK)
    {
        page_show(wm);
    }
}

/* The ssh server's end, on the reaper's thread: it waits for its lines. */
static void ssh_end(void *arg)
{
    (void)arg;
    sx_services_stop_run(s_services, SX_SSH_SERVICE, SSH_FAREWELL);
    SDL_SetAtomicInt(&s_shutdown.ssh_gone, 1);
}

/* The shutdown itself: nobody gets in any more, every session ends. */
static void shutdown_go(SxWm *wm)
{
    logout_forget();
    shutdown_forget(wm);
    s_shutdown.phase = SHUTDOWN_ENDING;
    s_shutdown.since = SDL_GetTicks();
    s_shutdown.system = false;
    s_shutdown.asked_at = 0;
    SDL_Log("shutting down");
    /* A stop SYSTEM began before is waited for by the reaper (shutdown_ending). */
    char why[256];
    const bool ssh = sx_services_stop_begin(s_services, SX_SSH_SERVICE, SX_SERVICES_ADMIN, why,
                                            sizeof why) == 0;
    SDL_SetAtomicInt(&s_shutdown.ssh_gone, ssh ? 0 : 1);
    if (ssh)
    {
        sx_reaper_add(s_reaper, ssh_end, NULL);
    }
    SxLoginInfo list[SX_LOGINS_MAX];
    const size_t n = sx_logins_list(s_logins, list, SX_LOGINS_MAX);
    for (size_t i = 0; i < n; i++)
    {
        if (list[i].kind == SX_LOGIN_DESKTOP && list[i].state != SX_LOGIN_ENDING)
        {
            session_end(wm, list[i].number);
        }
        else if (list[i].kind != SX_LOGIN_DESKTOP)
        {
            (void)sx_login_set_ending(s_logins, list[i].number); /* its line removes it */
        }
    }
    page_show(wm);
    s_page_mode = PAGE_DOWN;
    sx_page_init(&s_page, "Shutting down");
}

/* What is left, on the log-in page: nobody is logged in to ask in a box. */
static void page_show_left(const char *names)
{
    if (s_page_mode != PAGE_ASK)
    {
        s_page_mode = PAGE_ASK;
        s_mouse_window = -1;
        page_wipe();
        sx_page_init(&s_page, "Shut down?");
        (void)sx_page_add_button(&s_page, "Shut down");
        (void)sx_page_add_button(&s_page, "Cancel");
        sx_page_set_focus(&s_page, 1); /* a key typed too many presses Cancel */
        (void)snprintf(s_page.notes[0], sizeof s_page.notes[0],
                       "Still running. Unsaved text is lost:");
    }
    /* A note is cut at the panel's width, so the names get two. */
    size_t n = SDL_strlen(names);
    if (n > PAGE_NOTE_FIT)
    {
        n = PAGE_NOTE_FIT;
        while (n > 0 && names[n] != ' ')
        {
            n--;
        }
        n = (n > 0) ? n : PAGE_NOTE_FIT;
    }
    (void)snprintf(s_page.notes[1], sizeof s_page.notes[1], "%.*s", (int)n, names);
    (void)snprintf(s_page.notes[2], sizeof s_page.notes[2], "%s",
                   names + n + ((names[n] == ' ') ? 1 : 0));
}

/* An admin wants it: ask the programs of every session to close, then ask about what is left. */
static void shutdown_begin(SxWm *wm)
{
    char names[LOGOUT_NAMES];
    if (s_shutdown.phase != SHUTDOWN_NONE)
    {
        return;
    }
    logout_forget();
    if (s_page_mode == PAGE_CHANGE && s_check.thread == NULL)
    {
        s_page_mode = PAGE_LOGIN; /* the desktop, so that the question is seen */
        page_wipe();
    }
    if (sx_shutdown_left(s_subsystems, s_procs, s_logins, s_login, 0, names, sizeof names) == 0)
    {
        shutdown_go(wm);
        return;
    }
    s_shutdown.phase = SHUTDOWN_ASKING;
    s_shutdown.session = s_login;
    s_shutdown.box = 0;
    s_shutdown.ask_at = SDL_GetTicks() + SX_LOGOUT_ANSWER_MS; /* as a log-out */
    SDL_zero(s_shutdown.asked);
    SDL_SetAtomicInt(&s_shutdown.answer, SX_QUESTION_OPEN);
    sx_shutdown_ask(wm, s_win, s_logins, &s_shutdown.asked);
}

/* A shutdown that asks. */
static void shutdown_asking(SxWm *wm)
{
    char names[LOGOUT_NAMES];
    if (s_shutdown.session != s_login)
    {
        shutdown_forget(wm); /* locked, logged in or logged out meanwhile */
        return;
    }
    const bool shown = s_shutdown.box != 0 || s_page_mode == PAGE_ASK;
    if (!shown)
    {
        sx_shutdown_ask(wm, s_win, s_logins, &s_shutdown.asked);
    }
    const size_t left = sx_shutdown_left(s_subsystems, s_procs, s_logins, s_login, s_shutdown.box,
                                         names, sizeof names);
    /* The log-out's rule (sx_ask_step): the programs' own boxes first, the system's question
     * SX_LOGOUT_ANSWER_MS after the last one. With nobody logged in, the question is on the
     * log-in page, and no program box can be seen there. */
    const SxAskSeen seen = {.now = SDL_GetTicks(),
                            .left = left,
                            .answer = SDL_GetAtomicInt(&s_shutdown.answer),
                            .box_open = s_login != 0 && sx_logout_box_open(wm, s_login),
                            .refused = sx_logout_refused(s_win, &s_shutdown.asked),
                            .shown = shown};
    const SxAskStep step = sx_ask_step(&s_shutdown.ask_at, &seen);
    if (step == SX_ASK_GO)
    {
        shutdown_go(wm);
    }
    else if (step == SX_ASK_CANCEL)
    {
        shutdown_forget(wm); /* Cancel in the system's question or in a program's own */
    }
    else if (s_login == 0 && (shown || step == SX_ASK_SHOW))
    {
        page_show_left(names);
    }
    else if (step == SX_ASK_SHOW)
    {
        char text[LOGOUT_NAMES + 64];
        char why[256] = "";
        (void)snprintf(text, sizeof text, "Still running: %s. Unsaved text is lost.", names);
        const SxProgramWhere where = {.user = login_user_name(), .session = s_login};
        s_shutdown.box = sx_program_start(
            s_subsystems, &where, sx_shutdown_question_program()->name, text, why, sizeof why);
        if (s_shutdown.box == 0)
        {
            SDL_Log("shutdown: %s", why);
            shutdown_forget(wm);
        }
    }
}

/* Whether a shutdown waits on the desktop of a logged-in user: then the desktop is locked. */
static bool shutdown_waits(void)
{
    return s_shutdown.phase == SHUTDOWN_ASKING && s_login != 0 && s_shutdown.session == s_login;
}

/* The shutdown question's program; 0 none. */
static uint32_t shutdown_box(void)
{
    return s_shutdown.box;
}

/* The time is up: say in the log what has not ended. It is not freed. */
static void shutdown_name_left(void)
{
    SxLoginInfo list[SX_LOGINS_MAX];
    char names[LOGOUT_NAMES];
    const size_t n = sx_logins_list(s_logins, list, SX_LOGINS_MAX);
    for (size_t i = 0; i < n; i++)
    {
        const bool none =
            sx_logout_left(s_subsystems, s_procs, list[i].number, 0, names, sizeof names) == 0;
        SDL_Log("shutdown: not ended: %s, log-in session %u: %s", list[i].user,
                (unsigned)list[i].number, none ? "a terminal" : names);
    }
    uint32_t numbers[16];
    size_t count = sx_procs_system(s_procs, numbers, SDL_arraysize(numbers));
    count = SDL_min(count, SDL_arraysize(numbers));
    for (size_t i = 0; i < count; i++)
    {
        SxProcInfo info;
        if (sx_proc_info(s_procs, numbers[i], &info) == 0)
        {
            SDL_Log("shutdown: not ended: %s", info.name);
        }
    }
    if (SDL_GetAtomicInt(&s_shutdown.ssh_gone) == 0)
    {
        SDL_Log("shutdown: not ended: the ssh server");
    }
}

/* A shutdown that ends things: the sessions and the ssh server, then the programs of session 0. */
static void shutdown_ending(void)
{
    const Uint64 now = SDL_GetTicks();
    SxLoginInfo one;
    if (!s_shutdown.system && sx_logins_list(s_logins, &one, 1) == 0 &&
        SDL_GetAtomicInt(&s_shutdown.ssh_gone) != 0 && sx_reaper_wait(s_reaper, 0) == 0)
    {
        s_shutdown.system = true;
        s_shutdown.since = now;
    }
    if (s_shutdown.system &&
        sx_shutdown_stop_system(s_subsystems, s_procs, now, &s_shutdown.asked_at) == 0)
    {
        s_shutdown.phase = SHUTDOWN_DONE;
    }
    else if (now - s_shutdown.since >= SHUTDOWN_LIMIT_MS)
    {
        shutdown_name_left();
        s_shutdown.phase = SHUTDOWN_FORCED;
    }
}

/* Is the user an admin? Asked on a thread of its own, as the kernel thread may be slow. */
static int SDLCALL admin_thread(void *arg)
{
    (void)arg;
    s_admin.yes = sx_admin(s_runner, s_admin.user);
    SDL_SetAtomicInt(&s_admin.done, 1);
    wake_loop();
    return 0;
}

/* Shutdown was asked for on this machine: the menu, the page's button, the window's close box. */
static void shutdown_want(SxWm *wm)
{
    if (s_shutdown.phase != SHUTDOWN_NONE || s_admin.thread != NULL)
    {
        return;
    }
    if (s_runner == NULL)
    {
        shutdown_go(wm); /* no SINTRAN core: there are no users to ask, and nobody is logged in */
        return;
    }
    if (s_login == 0)
    {
        if (s_check.thread == NULL && s_page_mode != PAGE_SHUTDOWN)
        {
            sx_password_wipe(s_check.old, sizeof s_check.old);
            page_show(wm);
            s_page_mode = PAGE_SHUTDOWN;
            sx_page_init(&s_page, "Shut down");
            (void)sx_page_add_field(&s_page, "User", false);
            (void)sx_page_add_field(&s_page, "Password", true);
            (void)sx_page_add_button(&s_page, "Shut down");
            (void)sx_page_add_button(&s_page, "Cancel");
        }
        return;
    }
    (void)snprintf(s_admin.user, sizeof s_admin.user, "%s", login_user_name());
    s_admin.session = s_login;
    s_admin.since = SDL_GetTicks();
    s_admin.told = false;
    SDL_SetAtomicInt(&s_admin.done, 0);
    s_admin.thread = SDL_CreateThread(admin_thread, "admin", NULL);
    if (s_admin.thread == NULL)
    {
        SDL_Log("shutdown: no thread to ask who may: %s", SDL_GetError());
    }
}

/* A refusal (no shutdown, a row for SYSTEM only), in a box and in the log. */
static void notice_show(const char *text)
{
    char why[256] = "";
    const SxProgramWhere where = {.user = login_user_name(), .session = s_login};
    SDL_Log("%s", text);
    if (sx_program_start(s_subsystems, &where, sx_notice_program()->name, text, why, sizeof why) ==
        0)
    {
        SDL_Log("%s", why);
    }
}

/* ---- services (services/services.h; PLAN "The ssh server as the first service") ---- */

/* A stop that asks SYSTEM first: who is connected, Stop or Cancel. */
static struct
{
    char name[SX_SERVICE_NAME_MAX + 1]; /* "" none */
    uint32_t box;                       /* the question's program number, 0 none */
    SDL_AtomicInt answer;               /* SX_QUESTION_ */
} s_svc_ask;

/* The service's stop, on the reaper's thread: it waits for the users' lines. */
static void service_stop_run(void *arg)
{
    sx_services_stop_run(s_services, arg, SX_SSH_STOPPING);
}

static void service_ask_forget(void)
{
    if (s_svc_ask.box != 0)
    {
        (void)sx_program_stop(s_subsystems, s_svc_ask.box); /* -1: answered, so it has ended */
    }
    s_svc_ask.name[0] = '\0';
    s_svc_ask.box = 0;
    SDL_SetAtomicInt(&s_svc_ask.answer, SX_QUESTION_OPEN);
}

/* When the ssh server is stopping (itself, or as a service that depends on a stopped one): the
 * ssh users' log-in sessions end; their lines remove them, as at a shutdown. */
static void ssh_users_end(void)
{
    SxServiceState st = SX_SERVICE_STOPPED;
    if (sx_services_state(s_services, SX_SSH_SERVICE, &st) != 0 || st != SX_SERVICE_STOPPING)
    {
        return;
    }
    SxLoginInfo list[SX_LOGINS_MAX];
    const size_t n = sx_logins_list(s_logins, list, SX_LOGINS_MAX);
    for (size_t i = 0; i < n && i < SX_LOGINS_MAX; i++)
    {
        if (list[i].kind == SX_LOGIN_SSH)
        {
            (void)sx_login_set_ending(s_logins, list[i].number); /* its line removes it */
        }
    }
}

/* The Services tool's stop (SxSvcHost.stop), on the tool's own thread: as service_stop_now, but
 * the stop runs here and is waited for, so that a restart can start it again after. */
static int tool_stop(void *ctx, const char *name, const char *user, char *why, size_t whyn)
{
    (void)ctx;
    if (sx_services_stop_begin(s_services, name, user, why, whyn) != 0)
    {
        return -1;
    }
    ssh_users_end();
    sx_services_stop_run(s_services, name, SX_SSH_STOPPING);
    (void)snprintf(why, whyn, "service %s stopped", name);
    return 0;
}

/* Stop it now: the ssh users' sessions end (their lines remove them, as at a shutdown), each
 * user is told, the server stops on the reaper's thread. */
static int service_stop_now(const char *name, char *why, size_t whyn)
{
    static char stopping[SX_SERVICE_NAME_MAX + 1];
    if (sx_services_stop_begin(s_services, name, login_user_name(), why, whyn) != 0)
    {
        return -1;
    }
    ssh_users_end();
    (void)snprintf(stopping, sizeof stopping, "%s", name);
    sx_reaper_add(s_reaper, service_stop_run, stopping);
    (void)snprintf(why, whyn, "stopping");
    return 0;
}

/* SYSTEM stops a service: with users connected the system's question names them first.
 * answer: "stop" or "cancel" for that question, "" none. */
static int service_stop_want(const char *name, const char *answer, char *why, size_t whyn)
{
    if (SDL_strcmp(answer, "cancel") == 0)
    {
        const bool waiting = s_svc_ask.name[0] != '\0';
        service_ask_forget();
        (void)snprintf(why, whyn, waiting ? "not stopped" : "no stop is waiting");
        return waiting ? 0 : -1;
    }
    char names[LOGOUT_NAMES];
    char deps[LOGOUT_NAMES];
    const size_t users = sx_services_users(s_services, name, names, sizeof names);
    const size_t dependants = sx_services_dependants(s_services, name, deps, sizeof deps);
    if ((users == 0 && dependants == 0) || SDL_strcmp(answer, "stop") == 0)
    {
        service_ask_forget();
        return service_stop_now(name, why, whyn);
    }
    SxServiceState st = SX_SERVICE_STOPPED;
    if (s_login == 0 || SDL_strcasecmp(login_user_name(), SX_SERVICES_ADMIN) != 0 ||
        sx_services_state(s_services, name, &st) != 0 || st != SX_SERVICE_RUNNING)
    {
        /* refused: it says why */
        return sx_services_stop_begin(s_services, name, login_user_name(), why, whyn);
    }
    if (s_svc_ask.box == 0)
    {
        char text[2 * LOGOUT_NAMES + 128];
        (void)snprintf(text, sizeof text, "%s%s%s%s%s", (dependants > 0) ? "It also stops: " : "",
                       (dependants > 0) ? deps : "", (dependants > 0) ? ". " : "",
                       (users > 0) ? "Connected: " : "",
                       (users > 0) ? names : "");
        if (users > 0)
        {
            const size_t used = strlen(text);
            (void)snprintf(text + used, sizeof text - used,
                           ". They are told, their programs end and they are logged out.");
        }
        const SxProgramWhere where = {.user = login_user_name(), .session = s_login};
        (void)snprintf(s_svc_ask.name, sizeof s_svc_ask.name, "%s", name);
        SDL_SetAtomicInt(&s_svc_ask.answer, SX_QUESTION_OPEN);
        s_svc_ask.box = sx_program_start(s_subsystems, &where,
                                         sx_service_question_program()->name, text, why, whyn);
        if (s_svc_ask.box == 0)
        {
            s_svc_ask.name[0] = '\0';
            return -1;
        }
    }
    (void)snprintf(why, whyn, "asking: %s%s%s", names,
                   (dependants > 0) ? ((users > 0) ? "; it also stops " : "it also stops ") : "",
                   (dependants > 0) ? deps : "");
    return 0;
}

/* Once a frame: the answer to a stop's question; a log-out or lock meanwhile forgets it. */
static void service_tick(void)
{
    if (s_svc_ask.name[0] == '\0')
    {
        return;
    }
    const int answer = SDL_GetAtomicInt(&s_svc_ask.answer);
    char why[256] = "";
    if (s_login == 0 || answer == SX_QUESTION_CANCEL)
    {
        service_ask_forget();
    }
    else if (answer == SX_QUESTION_YES)
    {
        char name[SX_SERVICE_NAME_MAX + 1];
        (void)snprintf(name, sizeof name, "%s", s_svc_ask.name);
        s_svc_ask.box = 0; /* answered: it has ended */
        service_ask_forget();
        if (service_stop_now(name, why, sizeof why) != 0)
        {
            notice_show(why);
        }
    }
}

/* Once a frame: a question who may shut down, and a shutdown that is going on. */
static void shutdown_tick(SxWm *wm)
{
    if (s_admin.thread != NULL && SDL_GetAtomicInt(&s_admin.done) != 0)
    {
        SDL_WaitThread(s_admin.thread, NULL);
        s_admin.thread = NULL;
        if (s_admin.session == s_login && s_admin.yes)
        {
            shutdown_begin(wm);
        }
        else if (s_admin.session == s_login)
        {
            char text[256];
            (void)snprintf(text, sizeof text, SX_NOTICE_NOT_ADMIN, s_admin.user);
            notice_show(text);
        }
    }
    else if (s_admin.thread != NULL && !s_admin.told && s_admin.session == s_login &&
             SDL_GetTicks() - s_admin.since >= SHUTDOWN_LIMIT_MS)
    {
        s_admin.told = true;
        notice_show("Shutdown: the SINTRAN core does not answer, so it is not known who is in "
                        "the group ADMIN.");
    }
    if (s_shutdown.phase == SHUTDOWN_ASKING)
    {
        shutdown_asking(wm);
    }
    else if (s_shutdown.phase == SHUTDOWN_ENDING)
    {
        shutdown_ending();
    }
}

/* An answer to a shutdown that asks, from MCP. */
static int shutdown_answer(SxWm *wm, const char *answer, char *why, size_t whyn)
{
    if (s_shutdown.phase != SHUTDOWN_ASKING)
    {
        (void)snprintf(why, whyn, "no shutdown is waiting");
        return -1;
    }
    if (SDL_strcmp(answer, "cancel") == 0)
    {
        shutdown_forget(wm);
        (void)snprintf(why, whyn, "not shut down");
    }
    else
    {
        shutdown_go(wm);
        (void)snprintf(why, whyn, "shutting down");
    }
    return 0;
}

/* A shutdown from MCP: the user of the session, an admin, wants it. */
static int shutdown_from_mcp(SxWm *wm, uint32_t session, const char *answer, char *why, size_t whyn)
{
    if (session != s_login)
    {
        (void)snprintf(why, whyn, "the desktop's user has changed meanwhile");
        return -1;
    }
    shutdown_begin(wm);
    if (s_shutdown.phase == SHUTDOWN_ASKING && SDL_strcmp(answer, "anyway") == 0)
    {
        shutdown_go(wm);
    }
    if (s_shutdown.phase != SHUTDOWN_ASKING)
    {
        (void)snprintf(why, whyn, "shutting down");
        return 0;
    }
    char names[LOGOUT_NAMES];
    (void)sx_shutdown_left(s_subsystems, s_procs, s_logins, s_login, s_shutdown.box, names,
                           sizeof names);
    (void)snprintf(why, whyn, "asking: %s", names);
    return 0;
}

/* A button of the log-in page was pressed. */
static void page_press(SxWm *wm, int button)
{
    if (button < 0 || s_check.thread != NULL)
    {
        return;
    }
    if (s_page_mode == PAGE_CHOOSE || s_page_mode == PAGE_CHANGE)
    {
        password_press(wm, button);
    }
    else if (s_page_mode == PAGE_ASK)
    {
        SDL_SetAtomicInt(&s_shutdown.answer, (button == 0) ? SX_QUESTION_YES : SX_QUESTION_CANCEL);
    }
    else if (s_page_mode == PAGE_DOWN)
    {
        /* no buttons */
    }
    else if (button == 0)
    {
        capitals(s_check.user, sizeof s_check.user, s_page.fields[0].text);
        (void)snprintf(s_check.old, sizeof s_check.old, "%s", s_page.fields[1].text);
        check_start();
    }
    else if (s_page_mode == PAGE_SHUTDOWN)
    {
        page_show(wm);
    }
    else
    {
        shutdown_want(wm);
    }
}

/* An event while the log-in page is shown. */
static SxPageKey page_key(const SDL_KeyboardEvent *k)
{
    switch (k->key)
    {
    case SDLK_TAB:
        return ((k->mod & SDL_KMOD_SHIFT) != 0) ? SX_PAGE_KEY_BACKTAB : SX_PAGE_KEY_TAB;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        return SX_PAGE_KEY_ENTER;
    case SDLK_BACKSPACE:
        return SX_PAGE_KEY_BACKSPACE;
    case SDLK_DELETE:
        return SX_PAGE_KEY_DELETE;
    case SDLK_LEFT:
        return SX_PAGE_KEY_LEFT;
    case SDLK_RIGHT:
        return SX_PAGE_KEY_RIGHT;
    case SDLK_HOME:
        return SX_PAGE_KEY_HOME;
    case SDLK_END:
        return SX_PAGE_KEY_END;
    case SDLK_UP:
        return SX_PAGE_KEY_UP;
    case SDLK_DOWN:
        return SX_PAGE_KEY_DOWN;
    default:
        return SX_PAGE_KEY_NONE;
    }
}

static void page_event(const SDL_Event *ev, SxWm *wm)
{
    int button = -1;
    switch (ev->type)
    {
    case SDL_EVENT_KEY_DOWN:
        button = sx_page_key(&s_page, page_key(&ev->key));
        break;
    case SDL_EVENT_TEXT_INPUT:
        button = sx_page_text(&s_page, ev->text.text);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (ev->button.button == SDL_BUTTON_LEFT)
        {
            button = sx_page_click(&s_page, wm->desk_w, wm->desk_h, (int)ev->button.x,
                                   (int)ev->button.y);
        }
        break;
    default:
        break;
    }
    page_press(wm, button);
}

/* The VM manager's MCP tools: sx_vm_act as the desktop's user, the call the window makes. */
static int vm_from_mcp(const UiRequest *r)
{
    return sx_vm_act(sx_runner_root(s_runner), login_user_name(), r->user, r->name,
                     r->answer, r->out, r->outn);
}

/* A service tool's start or stop, on the UI thread. */
static int service_from_mcp(const UiRequest *r)
{
    if (s_login == 0)
    {
        (void)snprintf(r->out, r->outn, "nobody is logged in on the desktop; only %s may",
                       SX_SERVICES_ADMIN);
        return -1;
    }
    if (SDL_strcmp(r->user, "start") == 0)
    {
        return sx_services_start(s_services, r->name, login_user_name(), r->out, r->outn);
    }
    if (SDL_strcmp(r->user, "set_mode") == 0)
    {
        /* The Services tool's words, or the record's. */
        static const struct
        {
            const char *word;
            SxSvcAction action;
        } MODES[] = {{"automatic", SX_SVC_AUTOMATIC}, {"boot", SX_SVC_AUTOMATIC},
                     {"manual", SX_SVC_MANUAL},       {"disabled", SX_SVC_DISABLED}};
        for (size_t i = 0; i < sizeof MODES / sizeof MODES[0]; i++)
        {
            if (SDL_strcasecmp(r->answer, MODES[i].word) == 0)
            {
                return sx_svc_act(&s_svc_host, login_user_name(), MODES[i].action, r->name, "",
                                  false, r->out, r->outn);
            }
        }
        (void)snprintf(r->out, r->outn, "mode: automatic, manual or disabled");
        return -1;
    }
    if (SDL_strcmp(r->user, "depends") == 0)
    {
        return sx_svc_act(&s_svc_host, login_user_name(), SX_SVC_DEPENDS, r->name, r->answer,
                          false, r->out, r->outn);
    }
    if (SDL_strcmp(r->user, "set_settings") == 0 || SDL_strcmp(r->user, "set_comment") == 0)
    {
        const SxSvcAction a = (r->user[4] == 's') ? SX_SVC_SETTINGS : SX_SVC_COMMENT;
        return sx_svc_act(&s_svc_host, login_user_name(), a, r->name, r->answer, false, r->out,
                          r->outn);
    }
    if (SDL_strcmp(r->user, "show") == 0)
    {
        /* The record as its file has it, then FAILED and why (sx_svc_detail's first part). */
        SxServiceRecord rec;
        if (SDL_strcasecmp(login_user_name(), SX_SERVICES_ADMIN) != 0 ||
            sx_services_record(s_services, r->name, &rec) != 0)
        {
            (void)snprintf(r->out, r->outn, "no service %s, or the desktop's user is not %s",
                           r->name, SX_SERVICES_ADMIN);
            return -1;
        }
        char *json = sx_service_record_json_text(&rec);
        char detail[512];
        sx_svc_detail(s_services, r->name, detail, sizeof detail);
        (void)snprintf(r->out, r->outn, "%s%s%s", (json != NULL) ? json : "",
                       (SDL_strncmp(detail, "FAILED: ", 8) == 0) ? detail : "",
                       (SDL_strncmp(detail, "FAILED: ", 8) == 0) ? "\n" : "");
        const int rc = (json != NULL) ? 0 : -1;
        free(json);
        return rc;
    }
    return service_stop_want(r->name, r->answer, r->out, r->outn);
}

/* The renderer the desktop is drawn with: the picture tool draws a frame of its own into it. */
/* A shown window as the MCP tools name it: its id in digits, otherwise its title (the one in
 * front, when several have that title). NULL when no shown window is that. UI thread. */
static SxWindow *window_by_spec(SxWm *wm, const char *spec)
{
    if (spec == NULL || spec[0] == '\0')
    {
        return NULL;
    }
    char *end = NULL;
    const long id = SDL_strtol(spec, &end, 10);
    const bool by_id = end != spec && *end == '\0';
    SxWindow *found = NULL;
    for (size_t i = 0; i < wm->count; i++)
    {
        SxWindow *w = &wm->windows[i];
        if (sx_wm_is_shown(wm, w) &&
            ((by_id && w->id == id) || (!by_id && SDL_strcmp(w->title, spec) == 0)))
        {
            found = w;
        }
    }
    return found;
}

static SDL_Renderer *s_ren;

/* UI thread: the desktop as drawn now, or one shown window of it, into a PNG file. */
static int screenshot_from_mcp(SxWm *wm, const UiRequest *r)
{
    if (s_ren == NULL)
    {
        (void)snprintf(r->out, r->outn, "screenshot: no renderer");
        return -1;
    }
    SDL_Rect crop = {0, 0, 0, 0};
    /* The log-in or change-password page covers the whole desktop: "page" is all of it. */
    bool one = r->answer != NULL && r->answer[0] != '\0' &&
               !(page_is_shown() && SDL_strcmp(r->answer, "page") == 0);
    const SxWindow *found = NULL;
    if (one)
    {
        found = window_by_spec(wm, r->answer);
        if (found == NULL)
        {
            (void)snprintf(r->out, r->outn, "screenshot: no shown window is called %s", r->answer);
            return -1;
        }
        /* The frame, kept inside the desktop. */
        const int x0 = SDL_max(found->frame.x, 0);
        const int y0 = SDL_max(found->frame.y, 0);
        const int x1 = SDL_min(found->frame.x + found->frame.w, wm->desk_w);
        const int y1 = SDL_min(found->frame.y + found->frame.h, wm->desk_h);
        crop = (SDL_Rect){x0, y0, x1 - x0, y1 - y0};
        if (crop.w <= 0 || crop.h <= 0)
        {
            (void)snprintf(r->out, r->outn, "screenshot: %s is outside the desktop", r->answer);
            return -1;
        }
    }
    if (found != NULL)
    {
        /* That window alone on the desktop's colour: drawn whole even where other windows, the
         * taskbar or the page cover it on the screen. */
        const uint32_t back = DESKTOP_BACKDROP;
        SDL_SetRenderDrawColor(s_ren, (Uint8)((back >> 16) & 0xFFu), (Uint8)((back >> 8) & 0xFFu),
                               (Uint8)(back & 0xFFu), 255);
        SDL_RenderClear(s_ren);
        draw_window(s_ren, found, found == sx_wm_focused(wm));
    }
    else
    {
        draw_frame(s_ren, wm, true, false);
    }
    SDL_Surface *shot = SDL_RenderReadPixels(s_ren, one ? &crop : NULL);
    if (shot == NULL)
    {
        (void)snprintf(r->out, r->outn, "screenshot: %s", SDL_GetError());
        return -1;
    }
    const bool saved = SDL_SavePNG(shot, r->name);
    const int w = shot->w;
    const int h = shot->h;
    SDL_DestroySurface(shot);
    if (!saved)
    {
        (void)snprintf(r->out, r->outn, "screenshot: %s: %s", r->name, SDL_GetError());
        return -1;
    }
    (void)snprintf(r->out, r->outn, "%dx%d %s", w, h, r->name);
    return 0;
}

/* UI thread: the shown windows, "id title" a line, front last. */
static int window_list_from_mcp(SxWm *wm, const UiRequest *r)
{
    size_t at = 0;
    r->out[0] = '\0';
    for (size_t i = 0; i < wm->count && at < r->outn; i++)
    {
        const SxWindow *w = &wm->windows[i];
        if (!sx_wm_is_shown(wm, w))
        {
            continue;
        }
        const int n = snprintf(r->out + at, r->outn - at, "%d %s\n", w->id, w->title);
        at += (n > 0) ? (size_t)n : 0u;
    }
    return 0;
}

/* UI thread: place the shown window called r->name (the one in front of that name) and size
 * its frame (sx_wm_place); out gets the frame it got. */
static int window_place_from_mcp(SxWm *wm, const UiRequest *r)
{
    const SxWindow *found = NULL;
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *w = &wm->windows[i];
        if (sx_wm_is_shown(wm, w) && SDL_strcmp(w->title, r->name) == 0)
        {
            found = w;
        }
    }
    if (found == NULL)
    {
        (void)snprintf(r->out, r->outn, "window_place: no shown window is called %s", r->name);
        return -1;
    }
    const int id = found->id;
    if (sx_wm_place(wm, id, r->place[0], r->place[1], r->place[2], r->place[3]) != 0)
    {
        (void)snprintf(r->out, r->outn,
                       "window_place: %s is maximised, or %dx%d leaves no room for contents",
                       r->name, r->place[2], r->place[3]);
        return -1;
    }
    /* A placed window comes to the front, as a window dragged with the mouse does. The raise
     * reorders the window array, so the window is found again by its id. */
    (void)sx_wm_raise(wm, id);
    found = sx_wm_find(wm, id);
    (void)snprintf(r->out, r->outn, "%d %d %d %d", found->frame.x, found->frame.y,
                   found->frame.w, found->frame.h);
    return 0;
}

static int menu_open_from_mcp(SxWm *wm, int *next_number, const UiRequest *r);
static int emulation_from_mcp(SxWm *wm, const UiRequest *r);
static int console_login_from_mcp(SxWm *wm, const UiRequest *r);
static void handle_event(const SDL_Event *ev, SxWm *wm, int *next_number);

/* ---- the desktop tools on windows (MCP window_*; every action as the mouse and keys do it) */

static const char *window_kind_name(SxContentKind k)
{
    switch (k)
    {
    case SX_CONTENT_TERMINAL:
        return "terminal";
    case SX_CONTENT_TASKS:
        return "tasks";
    case SX_CONTENT_FILES:
        return "files";
    case SX_CONTENT_PROGRAM:
        return "program";
    case SX_CONTENT_KEYBOARD:
        return "keyboard";
    default:
        return "?";
    }
}

/* Append to out at *at, printf-style; stops quietly when out is full. */
/* SDL_PRINTF_VARARG_FUNC: fmt goes to SDL_vsnprintf, so the compiler checks every caller against
 * SDL printf (clang -Wformat-nonliteral refused the call without it on macOS). */
static void act_put(char *out, size_t n, size_t *at, SDL_PRINTF_FORMAT_STRING const char *fmt, ...)
    SDL_PRINTF_VARARG_FUNC(4);
static void act_put(char *out, size_t n, size_t *at, const char *fmt, ...)
{
    if (*at + 1u >= n)
    {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    const int k = SDL_vsnprintf(out + *at, n - *at, fmt, ap);
    va_end(ap);
    *at = (k < 0) ? *at : SDL_min(n - 1u, *at + (size_t)k);
}

/* window_list with kinds: "id kind state title" a line, front last; state is focus (it has
 * the keyboard), back or minimized. The log-in or change-password page, while it covers the
 * desktop, is first, as id 0, kind page, title its heading; it then has the keyboard. */
static int windows_from_mcp(SxWm *wm, const UiRequest *r)
{
    size_t at = 0;
    r->out[0] = '\0';
    const bool page = page_is_shown();
    if (page)
    {
        act_put(r->out, r->outn, &at, "0 page focus %s\n", s_page.heading);
    }
    const SxWindow *front = sx_wm_focused(wm);
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *w = &wm->windows[i];
        if (!sx_wm_is_shown(wm, w))
        {
            continue;
        }
        const char *state = w->minimized ? "minimized" : ((w == front && !page) ? "focus" : "back");
        act_put(r->out, r->outn, &at, "%d %s %s %s\n", w->id, window_kind_name(w->kind), state,
                w->title);
    }
    return 0;
}

/* The page as text: heading, fields (a secret one as stars), buttons with the point a click
 * on them takes (desktop pixels), the focus marked "> ", the error and notes. */
static int page_read(SxWm *wm, const UiRequest *r)
{
    size_t at = 0;
    r->out[0] = '\0';
    act_put(r->out, r->outn, &at, "page %s\n", s_page.heading);
    for (int i = 0; i < s_page.field_count; i++)
    {
        const SxPageField *f = &s_page.fields[i];
        const SxRect rc = sx_page_field_rect(&s_page, wm->desk_w, wm->desk_h, i);
        act_put(r->out, r->outn, &at, "%sfield %d,%d %s: ", (s_page.focus == i) ? "> " : "  ",
                rc.x + (rc.w / 2), rc.y + (rc.h / 2), f->label);
        if (f->secret)
        {
            for (size_t c = 0; f->text[c] != '\0'; c++)
            {
                act_put(r->out, r->outn, &at, "*");
            }
        }
        else
        {
            act_put(r->out, r->outn, &at, "%s", f->text);
        }
        act_put(r->out, r->outn, &at, "\n");
    }
    for (int i = 0; i < s_page.button_count; i++)
    {
        const SxRect rc = sx_page_button_rect(&s_page, wm->desk_w, wm->desk_h, i);
        act_put(r->out, r->outn, &at, "%sbutton %d,%d %s\n",
                (s_page.focus == s_page.field_count + i) ? "> " : "  ", rc.x + (rc.w / 2),
                rc.y + (rc.h / 2), s_page.buttons[i]);
    }
    if (s_page.error[0] != '\0')
    {
        act_put(r->out, r->outn, &at, "error %s\n", s_page.error);
    }
    for (int i = 0; i < SX_PAGE_NOTES_MAX; i++)
    {
        if (s_page.notes[i][0] != '\0')
        {
            act_put(r->out, r->outn, &at, "note %s\n", s_page.notes[i]);
        }
    }
    return 0;
}

/* An 80 x 25 grid as text, trailing spaces taken off each row. */
static void grid_text(const char *grid, char *out, size_t n, size_t *at)
{
    for (int row = 0; row < SX_CONSOLE_ROWS; row++)
    {
        const char *line = grid + ((size_t)row * SX_CONSOLE_COLS);
        int len = SX_CONSOLE_COLS;
        while (len > 0 && line[len - 1] == ' ')
        {
            len--;
        }
        act_put(out, n, at, "%.*s\n", len, line);
    }
}

/* What a window shows, as text (window_read). */
/* window_read of an on-screen keyboard: a line for each key, `key x,y,w,h "c"`, its place counted
 * from the click tools' point (window_origin) as the keyboard is drawn now, and the character it
 * types without SHIFT in the terminal's keyboard language (rt_vkeyboard_char; "" for a key whose
 * label is a word). A key is listed only when a click at its middle reaches it, through the same
 * sums keyboard_click makes, so a test that clicks there presses that key. */
static void keyboard_read(const SxWindow *win, char *out, size_t n, size_t *at)
{
    const KeyboardWin *kw = win->content;
    const SxRect rc = sx_wm_content_rect(win);
    const SxRect o = window_origin(win);
    if (kw->term == NULL || rc.w <= 0 || rc.h <= 0 || kw->pix_w <= 0 || kw->pix_h <= 0)
    {
        return;
    }
    const int count = rt_vkeyboard_count();
    for (int i = 0; i < count; i++)
    {
        RtVKey k;
        if (rt_vkeyboard_key(i, &k) != 1)
        {
            continue;
        }
        /* library units -> the drawing's pixels (rt_vk_render_at) -> the window's points */
        const int x0 = rc.x + ((((k.x * kw->percent) / 100) * rc.w) / kw->pix_w);
        const int y0 = rc.y + ((((k.y * kw->percent) / 100) * rc.h) / kw->pix_h);
        const int x1 = rc.x + (((((k.x + k.width) * kw->percent) / 100) * rc.w) / kw->pix_w);
        const int y1 = rc.y + (((((k.y + k.height) * kw->percent) / 100) * rc.h) / kw->pix_h);
        const int mx = (x0 + x1) / 2;
        const int my = (y0 + y1) / 2;
        const int px = ((mx - rc.x) * kw->pix_w) / rc.w; /* keyboard_click's sums */
        const int py = ((my - rc.y) * kw->pix_h) / rc.h;
        if (rt_vk_render_at(kw->percent, px, py) != i)
        {
            continue;
        }
        const uint32_t ch = rt_vkeyboard_char(k.key, kw->term->keyboard.language, false, false);
        char text[8] = "";
        if (ch >= 0x20u && ch < 0x7fu && ch != '"')
        {
            text[0] = (char)ch;
        }
        act_put(out, n, at, "key %d,%d,%d,%d \"%s\"\n", x0 - o.x, y0 - o.y, x1 - x0, y1 - y0, text);
    }
}

static int window_read(SxWm *wm, const UiRequest *r, const SxWindow *win)
{
    size_t at = 0;
    r->out[0] = '\0';
    const SxRect rc = sx_wm_content_rect(win);
    switch (win->kind)
    {
    case SX_CONTENT_TERMINAL:
    {
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        (void)sx_console_read_grid(((Terminal *)win->content)->con, grid, NULL, NULL);
        grid_text(&grid[0][0], r->out, r->outn, &at);
        break;
    }
    case SX_CONTENT_TASKS:
    {
        /* The rows as drawn (draw_tasks): the shown part of the list, "> " on the chosen entry's
         * rows, and the last row. */
        static char grid[SX_CONSOLE_ROWS][SX_CONSOLE_COLS];
        TasksView *v = tasks_view(wm, win->id);
        if (v == NULL)
        {
            break;
        }
        const int n = tasks_lines(v);
        char line[SX_CONSOLE_COLS + 1];
        for (int row = 0; row < SX_CONSOLE_ROWS; row++)
        {
            tasks_row(v, n, row, line);
            SDL_memcpy(grid[row], line, SX_CONSOLE_COLS);
        }
        grid_text(&grid[0][0], r->out, r->outn, &at);
        break;
    }
    case SX_CONTENT_FILES:
        (void)sx_files_read(((const FilesWin *)win->content)->files, rc, window_origin(win),
                            r->out, r->outn);
        break;
    case SX_CONTENT_PROGRAM:
        if (sx_win_read(s_win, (uint32_t)(uintptr_t)win->content, r->out, r->outn) == 0)
        {
            (void)snprintf(r->out, r->outn, "window_read: %s has nothing to read", win->title);
            return -1;
        }
        break;
    case SX_CONTENT_KEYBOARD:
        keyboard_read(win, r->out, r->outn, &at);
        break;
    default:
        (void)snprintf(r->out, r->outn, "window_read: a %s window has no text",
                       window_kind_name(win->kind));
        return -1;
    }
    /* The menu bar after the contents, its places counted from the same point as the click
     * tools' (window_origin). */
    const SxMenuBar *bar = window_bar(wm, win);
    const size_t used = SDL_strlen(r->out);
    if (bar != NULL && used + 1u < r->outn)
    {
        (void)sx_menubar_read(bar, sx_wm_bar_rect(win), window_origin(win), r->out + used,
                              r->outn - used);
    }
    return 0;
}

/* A key name for window_type: modifiers first ("CTRL+S", "SHIFT+TAB"), then an SDL key name
 * ("Return", "Escape", "Tab", "Backspace", "Delete", "Up", "PageDown", "F1", "S"; any case);
 * ENTER and ESC as well. false when the name is no key. */
static bool key_from_name(const char *name, SDL_Keycode *key, SDL_Keymod *mod)
{
    *mod = SDL_KMOD_NONE;
    const char *rest = name;
    for (;;)
    {
        if (SDL_strncasecmp(rest, "CTRL+", 5) == 0)
        {
            *mod |= SDL_KMOD_LCTRL;
            rest += 5;
        }
        else if (SDL_strncasecmp(rest, "SHIFT+", 6) == 0)
        {
            *mod |= SDL_KMOD_LSHIFT;
            rest += 6;
        }
        else if (SDL_strncasecmp(rest, "ALT+", 4) == 0)
        {
            *mod |= SDL_KMOD_LALT;
            rest += 4;
        }
        else
        {
            break;
        }
    }
    if (SDL_strcasecmp(rest, "ENTER") == 0)
    {
        rest = "Return";
    }
    else if (SDL_strcasecmp(rest, "ESC") == 0)
    {
        rest = "Escape";
    }
    *key = SDL_GetKeyFromName(rest);
    return *key != SDLK_UNKNOWN;
}

/* Keys and text into the window with the keyboard, made into the events the keyboard gives. */
static int window_type(SxWm *wm, int *next_number, const UiRequest *r)
{
    for (size_t i = 0; i < r->key_count; i++)
    {
        SDL_Keycode key;
        SDL_Keymod mod;
        if (!key_from_name(r->keys[i], &key, &mod))
        {
            (void)snprintf(r->out, r->outn, "window_type: %s is not a key name", r->keys[i]);
            return -1;
        }
    }
    if (r->answer != NULL && r->answer[0] != '\0')
    {
        SDL_Event ev;
        SDL_zero(ev);
        ev.type = SDL_EVENT_TEXT_INPUT;
        ev.text.text = r->answer;
        handle_event(&ev, wm, next_number);
    }
    for (size_t i = 0; i < r->key_count; i++)
    {
        SDL_Event ev;
        SDL_zero(ev);
        ev.type = SDL_EVENT_KEY_DOWN;
        (void)key_from_name(r->keys[i], &ev.key.key, &ev.key.mod);
        ev.key.scancode = SDL_GetScancodeFromKey(ev.key.key, NULL);
        ev.key.down = true;
        handle_event(&ev, wm, next_number);
        ev.type = SDL_EVENT_KEY_UP;
        ev.key.down = false;
        handle_event(&ev, wm, next_number);
    }
    (void)snprintf(r->out, r->outn, "typed");
    return 0;
}

/* A mouse click at desktop x, y: a move there, then press and release (twice for a double
 * click), as the mouse gives them. */
static void click_at(SxWm *wm, int *next_number, int x, int y, int clicks, Uint8 button)
{
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = SDL_EVENT_MOUSE_MOTION;
    ev.motion.x = (float)x;
    ev.motion.y = (float)y;
    handle_event(&ev, wm, next_number);
    for (int c = 1; c <= clicks; c++)
    {
        SDL_zero(ev);
        ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        ev.button.button = button;
        ev.button.down = true;
        ev.button.clicks = (Uint8)c;
        ev.button.x = (float)x;
        ev.button.y = (float)y;
        handle_event(&ev, wm, next_number);
        ev.type = SDL_EVENT_MOUSE_BUTTON_UP;
        ev.button.down = false;
        handle_event(&ev, wm, next_number);
    }
}

static bool menu_row_is_heading(size_t row);

/* UI thread: window_drag (act "drag": press the left button at r->place[0], [1], move to [2],
 * [3] in steps of at most 8 pixels, release; desktop pixels, the same events a mouse gives) and
 * menu_show (act "menu": a click on the start button when the start menu is closed, then its
 * rows with their click points). */
static int desktop_mouse_from_mcp(SxWm *wm, int *next_number, const UiRequest *r, bool page)
{
    if (page)
    {
        (void)snprintf(r->out, r->outn, "the %s page covers the desktop", s_page.heading);
        return -1;
    }
    if (SDL_strcmp(r->user, "menu") == 0)
    {
        if (s_login == 0 || wm->locked)
        {
            (void)snprintf(r->out, r->outn, "menu_show: the desktop has no start menu now "
                           "(nobody logged in, or locked)");
            return -1;
        }
        if (!wm->menu_open)
        {
            const SxRect b = sx_wm_new_button_rect(wm);
            click_at(wm, next_number, b.x + (b.w / 2), b.y + (b.h / 2), 1, SDL_BUTTON_LEFT);
        }
        size_t used = 0;
        r->out[0] = '\0';
        for (size_t i = 0; i < wm->menu_count && used < r->outn; i++)
        {
            const SxRect it = sx_wm_menu_item_rect(wm, i);
            const int n = snprintf(r->out + used, r->outn - used, "%d,%d \"%s\"%s\n",
                                   it.x + (it.w / 2), it.y + (it.h / 2), wm->menu_items[i],
                                   menu_row_is_heading(i) ? " heading" : "");
            used += (n > 0) ? (size_t)n : 0u;
        }
        return wm->menu_open ? 0 : -1;
    }
    const int x0 = r->place[0];
    const int y0 = r->place[1];
    const int x1 = r->place[2];
    const int y1 = r->place[3];
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = SDL_EVENT_MOUSE_MOTION;
    ev.motion.x = (float)x0;
    ev.motion.y = (float)y0;
    handle_event(&ev, wm, next_number);
    SDL_zero(ev);
    ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    ev.button.button = SDL_BUTTON_LEFT;
    ev.button.down = true;
    ev.button.clicks = 1;
    ev.button.x = (float)x0;
    ev.button.y = (float)y0;
    handle_event(&ev, wm, next_number);
    const int dx = x1 - x0;
    const int dy = y1 - y0;
    const int far = SDL_max(SDL_abs(dx), SDL_abs(dy));
    const int steps = SDL_max(1, (far + 7) / 8);
    for (int s = 1; s <= steps; s++)
    {
        SDL_zero(ev);
        ev.type = SDL_EVENT_MOUSE_MOTION;
        ev.motion.state = SDL_BUTTON_LMASK;
        ev.motion.x = (float)(x0 + ((dx * s) / steps));
        ev.motion.y = (float)(y0 + ((dy * s) / steps));
        handle_event(&ev, wm, next_number);
    }
    SDL_zero(ev);
    ev.type = SDL_EVENT_MOUSE_BUTTON_UP;
    ev.button.button = SDL_BUTTON_LEFT;
    ev.button.down = false;
    ev.button.clicks = 1;
    ev.button.x = (float)x1;
    ev.button.y = (float)y1;
    handle_event(&ev, wm, next_number);
    (void)snprintf(r->out, r->outn, "dragged %d,%d to %d,%d", x0, y0, x1, y1);
    return 0;
}

/* UI thread: the window tools (SxMcpHost.window_act). r->user is the action, r->name the
 * window (id or title; "page" the log-in or change-password page). */
static int window_act_from_mcp(SxWm *wm, int *next_number, const UiRequest *r)
{
    const char *act = r->user;
    if (SDL_strcmp(act, "list") == 0)
    {
        return windows_from_mcp(wm, r);
    }
    if (SDL_strcmp(act, "clipboard") == 0)
    {
        /* clipboard_get (place[0] 0): the text on the clipboard, what a paste would give;
         * clipboard_paste with a text (place[0] 1): that text put on the clipboard first, as a
         * copy in another program does. */
        if (r->place[0] == 1)
        {
            if (!SDL_SetClipboardText((r->answer != NULL) ? r->answer : ""))
            {
                (void)snprintf(r->out, r->outn, "the clipboard took no text: %s", SDL_GetError());
                return -1;
            }
            sx_win_clipboard_has(s_win, SDL_HasClipboardText());
            (void)snprintf(r->out, r->outn, "on the clipboard");
            return 0;
        }
        char *text = SDL_HasClipboardText() ? SDL_GetClipboardText() : NULL;
        (void)snprintf(r->out, r->outn, "%s", (text != NULL) ? text : "");
        SDL_free(text);
        return 0;
    }
    const bool page = page_is_shown();
    if (SDL_strcmp(act, "drag") == 0 || SDL_strcmp(act, "menu") == 0)
    {
        return desktop_mouse_from_mcp(wm, next_number, r, page);
    }
    if (SDL_strcmp(act, "type") == 0 && (r->name == NULL || r->name[0] == '\0'))
    {
        return window_type(wm, next_number, r); /* the window that has the keyboard */
    }
    const bool to_page = SDL_strcmp(r->name, "page") == 0 || SDL_strcmp(r->name, "0") == 0;
    if (to_page && !page)
    {
        (void)snprintf(r->out, r->outn, "window_%s: no page is shown", act);
        return -1;
    }
    SxWindow *win = to_page ? NULL : window_by_spec(wm, r->name);
    if (!to_page && win == NULL)
    {
        (void)snprintf(r->out, r->outn, "window_%s: no shown window is %s", act, r->name);
        return -1;
    }
    if (!to_page && page && SDL_strcmp(act, "read") != 0)
    {
        (void)snprintf(r->out, r->outn, "window_%s: the %s page covers the desktop; act on it "
                       "(window \"page\") first", act, s_page.heading);
        return -1;
    }
    if (SDL_strcmp(act, "read") == 0)
    {
        return to_page ? page_read(wm, r) : window_read(wm, r, win);
    }
    if (SDL_strcmp(act, "boxes") == 0 && !to_page)
    {
        /* The title bar's boxes the window has, "name x,y,w,h" in desktop pixels, as drawn
         * (sx_wm_box_rect): a press and release there (window_drag) is a click on it. */
        static const struct
        {
            SxHitKind kind;
            const char *name;
        } BOXES[] = {{SX_HIT_CLOSE, "close"},       {SX_HIT_MAXIMIZE, "maximize"},
                     {SX_HIT_MINIMIZE, "minimize"}, {SX_HIT_KEYBOARD, "keyboard"},
                     {SX_HIT_WINDOW_MENU, "menu"}};
        size_t at = 0;
        r->out[0] = '\0';
        for (size_t i = 0; i < sizeof BOXES / sizeof BOXES[0]; i++)
        {
            const SxRect b = sx_wm_box_rect(win, BOXES[i].kind);
            if (b.w > 0)
            {
                act_put(r->out, r->outn, &at, "%s %d,%d,%d,%d\n", BOXES[i].name, b.x, b.y, b.w,
                        b.h);
            }
        }
        return 0;
    }
    if (SDL_strcmp(act, "raise") == 0)
    {
        if (to_page)
        {
            (void)snprintf(r->out, r->outn, "window_raise: the page is always in front");
            return 0;
        }
        const int id = win->id;
        (void)sx_wm_raise(wm, id); /* also brings a minimised window back (wm.c raise_one) */
        const SxWindow *now = sx_wm_focused(wm);
        (void)snprintf(r->out, r->outn, "%d %s", id,
                       (now != NULL && now->id == id) ? "focus" : "front, no keyboard");
        return 0;
    }
    if (SDL_strcmp(act, "close") == 0)
    {
        if (to_page)
        {
            if (s_page_mode != PAGE_CHANGE)
            {
                (void)snprintf(r->out, r->outn, "window_close: the log-in page cannot be closed");
                return -1;
            }
            page_press(wm, s_page.button_count - 1); /* Cancel, as its button */
            (void)snprintf(r->out, r->outn, "closed");
            return 0;
        }
        if (win->kind == SX_CONTENT_PROGRAM)
        {
            /* As the close box: the program gets a CLOSE event and decides. */
            sx_win_close_box(s_win, (uint32_t)(uintptr_t)win->content);
            (void)snprintf(r->out, r->outn, "asked");
            return 0;
        }
        close_window(wm, win->id);
        (void)snprintf(r->out, r->outn, "closed");
        return 0;
    }
    if (SDL_strcmp(act, "type") == 0)
    {
        if (!to_page)
        {
            (void)sx_wm_raise(wm, win->id);
        }
        return window_type(wm, next_number, r);
    }
    if (SDL_strcmp(act, "click") == 0 || SDL_strcmp(act, "scroll") == 0)
    {
        int x = r->place[0];
        int y = r->place[1];
        if (!to_page)
        {
            const int id = win->id;
            (void)sx_wm_raise(wm, id);
            win = sx_wm_find(wm, id);
            const SxRect rc = window_origin(win);
            if (x < 0 || y < 0 || x >= rc.w || y >= rc.h)
            {
                (void)snprintf(r->out, r->outn, "window_%s: %d,%d is outside the %dx%d "
                               "content of %s", act, x, y, rc.w, rc.h, win->title);
                return -1;
            }
            x += rc.x;
            y += rc.y;
        }
        if (SDL_strcmp(act, "scroll") == 0)
        {
            SDL_Event ev;
            SDL_zero(ev);
            ev.type = SDL_EVENT_MOUSE_WHEEL;
            ev.wheel.mouse_x = (float)x;
            ev.wheel.mouse_y = (float)y;
            ev.wheel.y = (float)r->place[2];
            ev.wheel.integer_y = r->place[2];
            ev.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
            handle_event(&ev, wm, next_number);
            (void)snprintf(r->out, r->outn, "scrolled %d at %d,%d", r->place[2], x, y);
            return 0;
        }
        const int clicks = (r->place[2] == 2) ? 2 : 1;
        click_at(wm, next_number, x, y, clicks, (r->place[3] == 3) ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT);
        (void)snprintf(r->out, r->outn, "clicked %d,%d", x, y);
        return 0;
    }
    (void)snprintf(r->out, r->outn, "window_act: %s is no action", act);
    return -1;
}

static int ui_run_one(SxWm *wm, int *next_number, const UiRequest *r)
{
    switch (r->kind)
    {
    case UI_OPEN_TERMINAL:
        if (s_login == 0 || terminal_open(wm, *next_number) == NULL)
        {
            return -1;
        }
        return (*next_number)++;
    case UI_CLOSE_TERMINAL:
        for (size_t i = 0; i < wm->count; i++)
        {
            const SxWindow *w = &wm->windows[i];
            if (w->kind == SX_CONTENT_TERMINAL && ((Terminal *)w->content)->number == r->number)
            {
                close_window(wm, w->id);
                return 0;
            }
        }
        return -1;
    case UI_QUIT:
        s_quit = true;
        return 0;
    case UI_LOCK:
        return desktop_lock(wm, r->out, r->outn);
    case UI_LOGOUT:
        return desktop_logout(wm, r->user, r->out, r->outn);
    case UI_LOGIN:
        return desktop_enter(wm, next_number, r->user, r->out, r->outn);
    case UI_SHUTDOWN:
        return shutdown_from_mcp(wm, r->session, r->user, r->out, r->outn);
    case UI_SHUTDOWN_ANSWER:
        return shutdown_answer(wm, r->user, r->out, r->outn);
    case UI_SERVICE:
        return service_from_mcp(r);
    case UI_VM:
        return vm_from_mcp(r);
    case UI_SCREENSHOT:
        return screenshot_from_mcp(wm, r);
    case UI_MENU_OPEN:
        return menu_open_from_mcp(wm, next_number, r);
    case UI_WINDOW_LIST:
        return window_list_from_mcp(wm, r);
    case UI_WINDOW_PLACE:
        return window_place_from_mcp(wm, r);
    case UI_WINDOW_ACT:
        return window_act_from_mcp(wm, next_number, r);
    case UI_EMULATION:
        return emulation_from_mcp(wm, r);
    case UI_CONSOLE_LOGIN:
        return console_login_from_mcp(wm, r);
    default:
        return -1;
    }
}

/* UI thread: run every waiting request. */
static void ui_run_queue(SxWm *wm, int *next_number)
{
    for (;;)
    {
        SDL_LockMutex(s_ui_lock);
        UiRequest *r = s_ui_queue;
        if (r != NULL)
        {
            s_ui_queue = r->next;
        }
        SDL_UnlockMutex(s_ui_lock);
        if (r == NULL)
        {
            return;
        }
        const int result = ui_run_one(wm, next_number, r);
        SDL_LockMutex(s_ui_lock);
        r->result = result;
        r->done = true;
        SDL_BroadcastCondition(s_ui_done);
        SDL_UnlockMutex(s_ui_lock);
    }
}

/* Close the terminal windows whose shell has asked for it (Terminal.exited). A LOGOUT at @ does
 * not: the window stays and waits for a log-in (shell_thread). */
static void close_exited(SxWm *wm)
{
    for (size_t i = wm->count; i > 0; i--)
    {
        const SxWindow *win = &wm->windows[i - 1];
        const int exited = (win->kind == SX_CONTENT_TERMINAL)
                               ? SDL_GetAtomicInt(&((Terminal *)win->content)->exited)
                               : 0;
        if (exited != 0)
        {
            close_window(wm, win->id);
        }
    }
}

/* UI thread, after the loop: no more requests; the waiting ones get -1. */
static void ui_close_queue(void)
{
    SDL_LockMutex(s_ui_lock);
    s_ui_closed = true;
    while (s_ui_queue != NULL)
    {
        UiRequest *r = s_ui_queue;
        s_ui_queue = r->next; /* read before done: the waiter's request lives on its stack */
        r->done = true;
    }
    SDL_BroadcastCondition(s_ui_done);
    SDL_UnlockMutex(s_ui_lock);
}

static int host_open_terminal(void *ctx)
{
    (void)ctx;
    return ui_call(UI_OPEN_TERMINAL, 0);
}

static int host_close_terminal(void *ctx, int number)
{
    (void)ctx;
    const int rc = ui_call(UI_CLOSE_TERMINAL, number);
    if (rc == 0)
    {
        /* The window is off the desktop; wait until the reaper has ended its SINTRAN session
         * (s_terms_ending), so the terminal number is free when the caller hears "closed". */
        SDL_LockMutex(s_end_lock);
        while (terminal_ending(number))
        {
            SDL_WaitCondition(s_end_cond, s_end_lock);
        }
        SDL_UnlockMutex(s_end_lock);
    }
    return rc;
}

static int host_quit(void *ctx)
{
    (void)ctx;
    return ui_call(UI_QUIT, 0);
}

static int host_session_list(void *ctx, char *out, size_t outn)
{
    (void)ctx;
    static const char *const KINDS[] = {"desktop", "telnet", "ssh"};
    static const char *const STATES[] = {"active", "locked", "ending"};
    SxLoginInfo list[SX_LOGINS_MAX];
    const size_t n = sx_logins_list(s_logins, list, SX_LOGINS_MAX);
    size_t at = 0;
    out[0] = '\0';
    for (size_t i = 0; i < n && at < outn; i++)
    {
        const int w = snprintf(out + at, outn - at, "%u %s %s %s %u\n", (unsigned)list[i].number,
                               list[i].user, KINDS[list[i].kind], STATES[list[i].state],
                               list[i].held);
        at += (w > 0) ? (size_t)w : 0u;
    }
    return 0;
}

static int host_lock(void *ctx, char *out, size_t outn)
{
    (void)ctx;
    (void)snprintf(out, outn, "locked");
    UiRequest r = {.kind = UI_LOCK, .out = out, .outn = outn};
    return ui_send(&r);
}

static int host_logout(void *ctx, const char *answer, char *out, size_t outn)
{
    (void)ctx;
    out[0] = '\0';
    UiRequest r = {.kind = UI_LOGOUT, .user = answer, .out = out, .outn = outn};
    return ui_send(&r);
}

static int host_login(void *ctx, const char *user, const char *password, char *out, size_t outn)
{
    (void)ctx;
    char name[SX_PAGE_TEXT_MAX + 1];
    capitals(name, sizeof name, user);
    const SxPasswordAnswer a = check_password(name, password);
    if (!may_enter(a))
    {
        (void)snprintf(out, outn, "%s", refused_text(a));
        return -1;
    }
    (void)snprintf(out, outn, "logged in");
    UiRequest r = {.kind = UI_LOGIN, .user = user, .out = out, .outn = outn};
    return ui_send(&r);
}

/* As the start menu does: the desktop's user, or on the log-in page the one whose name and password
 * are given, must be an admin. */
static int host_shutdown(void *ctx, const char *answer, const char *user, const char *password,
                         char *out, size_t outn)
{
    (void)ctx;
    UiRequest r = {.kind = UI_SHUTDOWN_ANSWER, .user = answer, .out = out, .outn = outn};
    if (answer[0] != '\0' && (ui_send(&r) == 0 || SDL_strcmp(answer, "cancel") == 0))
    {
        return r.result;
    }
    char name[SX_PAGE_TEXT_MAX + 1] = "";
    SxLoginInfo info;
    const uint32_t session = sx_login_desktop(s_logins);
    if (sx_login_info(s_logins, session, &info) == 0)
    {
        (void)snprintf(name, sizeof name, "%s", info.user);
    }
    else if (s_runner != NULL)
    {
        capitals(name, sizeof name, user);
        const SxPasswordAnswer a = check_password(name, password);
        if (!may_enter(a))
        {
            (void)snprintf(out, outn, "%s", refused_text(a));
            return -1;
        }
    }
    if (s_runner != NULL && !sx_admin(s_runner, name))
    {
        (void)snprintf(out, outn, SX_NOTICE_NOT_ADMIN, name);
        return -1;
    }
    r = (UiRequest){
        .kind = UI_SHUTDOWN, .session = session, .user = answer, .out = out, .outn = outn};
    return ui_send(&r);
}

/* The services, as the start menu's row: start and stop by the desktop's user, who must be
 * SYSTEM; the list by anyone. */
static int host_service(void *ctx, const char *action, const char *name, const char *answer,
                        char *out, size_t outn)
{
    (void)ctx;
    if (SDL_strcmp(action, "list") == 0)
    {
        (void)sx_services_list(s_services, out, outn);
        return 0;
    }
    UiRequest r = {.kind = UI_SERVICE,
                   .user = action,
                   .name = name,
                   .answer = answer,
                   .out = out,
                   .outn = outn};
    return ui_send(&r);
}

/* MCP inspect: the Inspector's text, read on the kernel thread (inspector.h). The MCP server is
 * the owner's own, on 127.0.0.1: it is not limited to SYSTEM as the start menu row is. */
static int host_inspect(void *ctx, const char *group, char *out, size_t outn)
{
    (void)ctx;
    return sx_inspect_text(s_runner, group, out, outn);
}

/* MCP network: the Network window's text (network_tool.h). */
static int host_network(void *ctx, char *out, size_t outn)
{
    (void)ctx;
    return sx_network_text(&s_network_host, out, outn);
}

/* MCP disc_*: the disc drives (host/sx_discs.h), changed on the kernel thread through the same function
 * as the Disc drives window (drives_tool.h). */
static int host_disc(void *ctx, const char *action, const char *device, int unit, const char *image, char *out,
                     size_t outn)
{
    (void)ctx;
    return sx_drives_call(s_runner, action, device, unit, image, out, outn);
}

static int host_vm(void *ctx, const char *action, const char *name, const char *text, char *out,
                   size_t outn)
{
    (void)ctx;
    UiRequest r = {
        .kind = UI_VM, .user = action, .name = name, .answer = text, .out = out, .outn = outn};
    return ui_send(&r);
}

static int host_screenshot(void *ctx, const char *path, const char *title, char *out, size_t outn)
{
    (void)ctx;
    UiRequest r = {.kind = UI_SCREENSHOT, .name = path, .answer = title, .out = out, .outn = outn};
    return ui_send(&r);
}

static int host_menu_open(void *ctx, const char *row, char *out, size_t outn)
{
    (void)ctx;
    UiRequest r = {.kind = UI_MENU_OPEN, .name = row, .out = out, .outn = outn};
    return ui_send(&r);
}

static int host_terminal_emulation(void *ctx, int number, const char *emulation, char *out,
                                   size_t outn)
{
    (void)ctx;
    UiRequest r = {.kind = UI_EMULATION, .number = number, .name = emulation, .out = out,
                   .outn = outn};
    return ui_send(&r);
}

static int host_console_login(void *ctx, int number, char *out, size_t outn)
{
    (void)ctx;
    UiRequest r = {.kind = UI_CONSOLE_LOGIN, .number = number, .out = out, .outn = outn};
    return ui_send(&r);
}

static int host_window_list(void *ctx, char *out, size_t outn)
{
    (void)ctx;
    UiRequest r = {.kind = UI_WINDOW_LIST, .out = out, .outn = outn};
    return ui_send(&r);
}

static int host_window_act(void *ctx, const char *action, const char *window, const char *text,
                           const char *const *keys, size_t key_count, const int nums[4], char *out,
                           size_t outn)
{
    (void)ctx;
    UiRequest r = {.kind = UI_WINDOW_ACT, .user = action, .name = window, .answer = text,
                   .keys = keys, .key_count = key_count, .out = out, .outn = outn};
    for (size_t i = 0; i < 4u; i++)
    {
        r.place[i] = nums[i];
    }
    return ui_send(&r);
}

static int host_window_place(void *ctx, const char *title, int x, int y, int w, int h,
                             char *out, size_t outn)
{
    (void)ctx;
    UiRequest r = {.kind = UI_WINDOW_PLACE, .name = title, .place = {x, y, w, h}, .out = out,
                   .outn = outn};
    return ui_send(&r);
}

static Terminal *terminal_focused(SxWm *wm)
{
    SxWindow *win = sx_wm_focused(wm);
    return (win != NULL && win->kind == SX_CONTENT_TERMINAL) ? (Terminal *)win->content : NULL;
}

/* The character of a terminal window under the mouse: the content rectangle shows the
 * terminal's 640 x 350 pixels scaled (draw_terminal); rt_render_cell_at finds the cell. */
static bool terminal_cell(const SxWindow *win, int x, int y, int *row, int *col)
{
    const SxRect rc = sx_wm_content_rect(win);
    if (win->kind != SX_CONTENT_TERMINAL || rc.w <= 0 || rc.h <= 0)
    {
        return false;
    }
    Terminal *t = win->content;
    if (t->tex_w <= 0 || t->tex_h <= 0)
    {
        return false; /* not drawn yet */
    }
    const int px = SDL_clamp((x - rc.x) * t->tex_w / rc.w, 0, t->tex_w - 1);
    const int py = SDL_clamp((y - rc.y) * t->tex_h / rc.h, 0, t->tex_h - 1);
    RtLook look = rt_render_look(t->screen->model);
    sx_keyboard_user_look(&t->look, &look);
    return rt_render_cell_at(t->screen, &look, px, py, row, col);
}

/* Clipboard text into a terminal's input, as typed keys go (sx_console_paste). */
static void terminal_paste(Terminal *t)
{
    if (t == NULL || !SDL_HasClipboardText())
    {
        return;
    }
    char *text = SDL_GetClipboardText();
    if (text != NULL)
    {
        (void)sx_console_paste(t->con, text, SDL_strlen(text));
        SDL_free(text);
    }
}

/* The marked text of a terminal to the clipboard; nothing when nothing is marked. */
static void terminal_copy(Terminal *t)
{
    if (t == NULL)
    {
        return;
    }
    enum { COPY_MAX = 25 * 80 * 4 + 25 + 1 }; /* every cell 4 bytes of UTF-8, a LF a row */
    char *text = SDL_malloc(COPY_MAX);
    if (text != NULL && sx_console_selection_text(t->con, text, COPY_MAX) > 0)
    {
        (void)SDL_SetClipboardText(text);
    }
    SDL_free(text);
}

/* A mouse press on the contents of a terminal window: the left button starts marking text,
 * the middle button pastes the clipboard. Window moves, the close box and the keyboard box
 * are hits of their own (sx_wm_hit) and never come here. */
static void terminal_press(SxWm *wm, int x, int y, Uint8 button)
{
    const SxHit hit = sx_wm_hit(wm, x, y);
    const SxWindow *win = (hit.kind == SX_HIT_CONTENT) ? sx_wm_find(wm, hit.window_id) : NULL;
    if (win == NULL || win->kind != SX_CONTENT_TERMINAL)
    {
        return;
    }
    Terminal *t = win->content;
    int row = 0;
    int col = 0;
    if (button == SDL_BUTTON_MIDDLE)
    {
        terminal_paste(t);
    }
    else if (button == SDL_BUTTON_LEFT && terminal_cell(win, x, y, &row, &col))
    {
        sx_console_select_start(t->con, row, col);
        s_select_window = win->id;
    }
}

/* The mouse moved while the left button marks text. */
static void terminal_drag(SxWm *wm, int x, int y)
{
    const SxWindow *win = (s_select_window >= 0) ? sx_wm_find(wm, s_select_window) : NULL;
    int row = 0;
    int col = 0;
    if (win != NULL && terminal_cell(win, x, y, &row, &col))
    {
        sx_console_select_to(((Terminal *)win->content)->con, row, col);
    }
}

/* The left button came up: the marked text, if any, goes to the clipboard and stays shown. */
static void terminal_release(SxWm *wm)
{
    const SxWindow *win = (s_select_window >= 0) ? sx_wm_find(wm, s_select_window) : NULL;
    s_select_window = -1;
    if (win != NULL && win->kind == SX_CONTENT_TERMINAL)
    {
        terminal_copy(win->content);
    }
}

/* A key pressed in a terminal window. At the shell it gives the editing code of key_byte;
 * while a program runs, the bytes the TDV 2200 sends for it (ESCAPE, function keys, cursor
 * keys: rt_keys_tdv_host). A key that types a character comes as text; with CTRL no text
 * comes, so its control byte goes in here. */
/* ---- a terminal window's emulation: its Terminal menu (owner, 2026-12-09) ----
 * The window is the terminal on the line, so the window's choice decides what the screen does
 * with the bytes and what the keys send. On SINTRAN III, SET-TERMINAL-TYPE only associates a
 * type number with a terminal (ND-60.050 SET-TERMINAL-TYPE, "Associate a terminal type number
 * with a terminal"); programs read it with MON 16B to know which codes to send. So a switch
 * here also sets the window's type, the number of that terminal in the system's VTM list
 * (DDBTABLES-G06:VTM: 103 "Tandberg TDV 2200/9S 25 ND-NOTIS", 6 "DEC VT100 (80 columns)").
 * A SET-TERMINAL-TYPE typed later changes the number only, as on SINTRAN. */
typedef struct
{
    const char *name; /* the menu row and the MCP name */
    RtModel model;
    int32_t type;     /* the SINTRAN terminal type it sets */
} Emulation;

static const Emulation EMULATIONS[] = {
    {"TDV 2200", RT_MODEL_TDV2200, SX_WINDOW_TERMINAL_TYPE},
    {"VT100", RT_MODEL_VT100, SX_VT100_TERMINAL_TYPE},
};
#define EMULATION_COUNT (sizeof EMULATIONS / sizeof EMULATIONS[0])
/* The console window's last Terminal menu row (terminal_menu_toggle). */
#define CONSOLE_LOGIN_ROW "Log in on console"
_Static_assert(EMULATION_COUNT + 1 <= SX_WM_POPUP_MAX, "the Terminal menu holds SX_WM_POPUP_MAX rows");

/* The index in EMULATIONS of a terminal's model now. */
static size_t emulation_of(const Terminal *t)
{
    const RtModel m = sx_console_model(t->con);
    for (size_t i = 0; i < EMULATION_COUNT; i++)
    {
        if (EMULATIONS[i].model == m)
        {
            return i;
        }
    }
    return 0;
}

/* Switch a terminal window to emulation i: the console's terminal and the session's type. The
 * on-screen keyboard is a TDV 2200's (rt_vkeyboard.h): a VT100 window closes it. */
static int terminal_set_emulation(SxWm *wm, Terminal *t, size_t i)
{
    if (t == NULL || i >= EMULATION_COUNT)
    {
        return -1;
    }
    if (sx_console_set_model(t->con, EMULATIONS[i].model) != 0)
    {
        return -1;
    }
    if (t->session != NULL)
    {
        (void)sx_session_set_terminal_type(s_runner, t->session, EMULATIONS[i].type);
    }
    if (EMULATIONS[i].model != RT_MODEL_TDV2200)
    {
        keyboard_orphan(wm, t);
    }
    for (size_t w = 0; w < wm->count; w++)
    {
        if (wm->windows[w].content == t)
        {
            /* the K box only on a TDV 2200 window: the keyboard there is a TDV 2200's */
            (void)sx_wm_set_keyboard_box(wm, wm->windows[w].id,
                                         EMULATIONS[i].model == RT_MODEL_TDV2200);
        }
    }
    return 0;
}

/* The window's Terminal menu, opened under its menu box: the emulations, a mark on the one in
 * use. */
static void terminal_menu_toggle(SxWm *wm, int id)
{
    const SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL || win->kind != SX_CONTENT_TERMINAL)
    {
        return;
    }
    if (wm->popup_open && wm->popup_window == id)
    {
        sx_wm_popup_close(wm);
        return;
    }
    static const char *rows[EMULATION_COUNT + 1];
    bool checked[EMULATION_COUNT + 1];
    bool greyed[EMULATION_COUNT + 1];
    const Terminal *t = win->content;
    const size_t now = emulation_of(t);
    for (size_t i = 0; i < EMULATION_COUNT; i++)
    {
        rows[i] = EMULATIONS[i].name;
        checked[i] = (i == now);
        greyed[i] = false;
    }
    /* The console window: "Log in on console" (console_login_start), greyed once chosen. */
    rows[EMULATION_COUNT] = CONSOLE_LOGIN_ROW;
    checked[EMULATION_COUNT] = false;
    greyed[EMULATION_COUNT] = t->shell != NULL;
    (void)sx_wm_popup_open(wm, id, rows, checked, greyed,
                           t->console ? EMULATION_COUNT + 1 : EMULATION_COUNT);
}

/* UI_CONSOLE_LOGIN: the MCP tool console_login, what the console window's menu row does. */
static int console_login_from_mcp(SxWm *wm, const UiRequest *r)
{
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *w = &wm->windows[i];
        if (w->kind == SX_CONTENT_TERMINAL && w->session == s_login &&
            ((Terminal *)w->content)->number == r->number)
        {
            Terminal *t = w->content;
            if (!t->console)
            {
                (void)snprintf(r->out, r->outn, "TERM %d is not the console window", r->number);
                return -1;
            }
            if (console_login_start(t) != 0)
            {
                (void)snprintf(r->out, r->outn, "TERM %d: the log-in is chosen already", r->number);
                return -1;
            }
            (void)snprintf(r->out, r->outn, "TERM %d is terminal 1: ESCAPE to log in", r->number);
            return 0;
        }
    }
    (void)snprintf(r->out, r->outn, "no terminal %d", r->number);
    return -1;
}

/* UI_EMULATION: the MCP tool terminal_emulation, what the menu does. */
static int emulation_from_mcp(SxWm *wm, const UiRequest *r)
{
    Terminal *t = NULL;
    for (size_t i = 0; i < wm->count && t == NULL; i++)
    {
        const SxWindow *w = &wm->windows[i];
        if (w->kind == SX_CONTENT_TERMINAL && ((Terminal *)w->content)->number == r->number)
        {
            t = w->content;
        }
    }
    if (t == NULL)
    {
        (void)snprintf(r->out, r->outn, "no terminal %d", r->number);
        return -1;
    }
    if (r->name != NULL && r->name[0] != '\0')
    {
        size_t i = 0;
        while (i < EMULATION_COUNT && SDL_strcasecmp(EMULATIONS[i].name, r->name) != 0)
        {
            i++;
        }
        if (i == EMULATION_COUNT)
        {
            (void)snprintf(r->out, r->outn, "no emulation %s: TDV 2200 or VT100", r->name);
            return -1;
        }
        if (terminal_set_emulation(wm, t, i) != 0)
        {
            (void)snprintf(r->out, r->outn, "TERM %d: the switch failed", r->number);
            return -1;
        }
    }
    const size_t now = emulation_of(t);
    (void)snprintf(r->out, r->outn, "TERM %d: %s, terminal type %d", r->number,
                   EMULATIONS[now].name, (int)EMULATIONS[now].type);
    return 0;
}

static void menu_sintran_help(SxWm *wm, int *next_number);

static void terminal_key(SxWm *wm, const SDL_KeyboardEvent *k, int b)
{
    Terminal *t = terminal_focused(wm);
    if (t == NULL)
    {
        return;
    }
    /* Ctrl+Shift+C copies the marked text, Ctrl+Shift+V pastes: as in Linux terminal programs;
     * Ctrl+C and Ctrl+V alone stay the control bytes 003 and 026 a SINTRAN program reads. */
    if (((k->mod & SDL_KMOD_CTRL) != 0) && ((k->mod & SDL_KMOD_SHIFT) != 0) &&
        ((k->mod & SDL_KMOD_ALT) == 0) && (k->key == SDLK_C || k->key == SDLK_V))
    {
        if (k->key == SDLK_C)
        {
            terminal_copy(t);
        }
        else
        {
            terminal_paste(t);
        }
        return;
    }
    /* Ctrl+Shift+H opens the SINTRAN help window (help_tool.h), or brings the open one up: as
     * the menu row does. Ctrl+H alone stays the control byte 010. */
    if (((k->mod & SDL_KMOD_CTRL) != 0) && ((k->mod & SDL_KMOD_SHIFT) != 0) &&
        ((k->mod & SDL_KMOD_ALT) == 0) && k->key == SDLK_H)
    {
        menu_sintran_help(wm, NULL);
        return;
    }
    /* Ctrl+Shift+T switches the window to the next emulation of its Terminal menu (TDV 2200,
     * VT100); Ctrl+T alone stays the control byte 024. */
    if (((k->mod & SDL_KMOD_CTRL) != 0) && ((k->mod & SDL_KMOD_SHIFT) != 0) &&
        ((k->mod & SDL_KMOD_ALT) == 0) && k->key == SDLK_T)
    {
        (void)terminal_set_emulation(wm, t, (emulation_of(t) + 1) % EMULATION_COUNT);
        return;
    }
    /* Shift+PageUp / Shift+PageDown move the window's view through the lines that rolled off
     * the top (sx_console_scroll_view), a page less one line at a time, as Linux terminal
     * programs do; unless the user's key map has a key of its own in that slot. Any other key
     * brings the live screen back first. */
    if ((k->key == SDLK_PAGEUP || k->key == SDLK_PAGEDOWN) &&
        (k->mod & (SDL_KMOD_SHIFT | SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) ==
            (k->mod & SDL_KMOD_SHIFT) &&
        (k->mod & SDL_KMOD_SHIFT) != 0)
    {
        RtKeymap map;
        sx_console_keymap(t->con, &map);
        if (rt_keymap_plain(&map, sdl_host_key(k->key), RT_MOD_SHIFT) == RT_KEYMAP_DEFAULT)
        {
            const int page = sx_console_rows(t->con) - 1;
            (void)sx_console_scroll_view(t->con, (k->key == SDLK_PAGEUP) ? page : -page);
            return;
        }
    }
    if (k->key != SDLK_LSHIFT && k->key != SDLK_RSHIFT && k->key != SDLK_LCTRL &&
        k->key != SDLK_RCTRL && k->key != SDLK_LALT && k->key != SDLK_RALT)
    {
        (void)sx_console_scroll_view(t->con, INT_MIN / 2); /* back to the live screen */
    }
    const int host = sdl_host_key(k->key);
    /* Shift+Insert pastes too (owner, 2026-12-05), unless the user's key map has a key of its
     * own in the Shift+Insert slot: then that key is sent, as the map says. */
    if (k->key == SDLK_INSERT &&
        (k->mod & (SDL_KMOD_SHIFT | SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) ==
            (k->mod & SDL_KMOD_SHIFT) &&
        (k->mod & SDL_KMOD_SHIFT) != 0)
    {
        RtKeymap map;
        sx_console_keymap(t->con, &map);
        if (rt_keymap_plain(&map, host, RT_MOD_SHIFT) == RT_KEYMAP_DEFAULT)
        {
            terminal_paste(t);
            return;
        }
    }
    const int rc = sx_console_host_key(t->con, host, sdl_host_mods(k->mod), b);
    if (rc == 1 && b >= 0 && ((k->mod & SDL_KMOD_CTRL) != 0))
    {
        (void)sx_console_put_key(t->con, (uint16_t)b);
    }
}

/* Text typed in a terminal window: each character as the terminal's keyboard sends it
 * (rt_keys_char): ASCII as it is, a national letter as the 7-bit code of the Norwegian set
 * (a TDV 2200), a character the set has not as nothing. */
static void terminal_text(SxWm *wm, const char *utf8)
{
    Terminal *t = terminal_focused(wm);
    if (t == NULL)
    {
        return;
    }
    (void)sx_console_scroll_view(t->con, INT_MIN / 2); /* back to the live screen */
    const RtModel model = sx_console_model(t->con);
    const RtLanguage lang = (model == RT_MODEL_VT100) ? RT_LANG_USASCII : sx_console_language(t->con);
    const char *p = utf8;
    while (*p != '\0')
    {
        const Uint32 cp = SDL_StepUTF8(&p, NULL);
        if (cp == 0)
        {
            break;
        }
        uint8_t out[RT_KEYS_MAX];
        const int n = rt_keys_char(cp, 0, lang, rt_keys_encoding(model), out, sizeof out);
        if (n == 1 && out[0] < 0200) /* a 7-bit line: a byte with bit 7 is not sent */
        {
            (void)sx_console_put_key(t->con, out[0]);
        }
    }
}


/* Open the task manager, or bring the open one to the front: a session has only one. */
static void tasks_open(SxWm *wm)
{
    for (size_t i = 0; i < wm->count; i++)
    {
        if (wm->windows[i].kind == SX_CONTENT_TASKS && wm->windows[i].session == s_login)
        {
            (void)sx_wm_raise(wm, wm->windows[i].id);
            return;
        }
    }
    const int id = sx_wm_open(wm, "Task manager", SX_CONTENT_TASKS, NULL, TASKS_BASE_W,
                              TASKS_BASE_H, TERM_DEF_SCALE, s_login);
    if (id > 0)
    {
        (void)tasks_view(wm, id); /* its view, in a slot of its own */
        /* The menu bar keeps its size while the list scales with the window (sx_wm_set_bar). */
        (void)sx_wm_set_bar(wm, id, sx_menubar_h());
    }
}

static void menu_new_terminal(SxWm *wm, int *next_number)
{
    if (terminal_open(wm, *next_number) != NULL)
    {
        (*next_number)++;
    }
}

/* Console (owner decision 2026-12-11; start menu, System tools): the window of terminal 1, for
 * any desktop user. It opens as a scrolling log of terminal 1 - the boot texts, the error-device
 * reports, the output of programs with no terminal of their own - kept in s_console1 from the
 * start; "Log in on console" in its Terminal menu makes it terminal 1 with SINTRAN's log-in
 * (console_login_start). Open already for this desktop user: it comes to the front. Left open by
 * another desktop user (hidden from this one): that one is only a log, as a lock or a user switch
 * ends a console log-in (console_logout), so it is closed and this user gets a window of his own. */
static void menu_console(SxWm *wm, int *next_number)
{
    const int open = console_window(wm);
    const SxWindow *win = (open >= 0) ? sx_wm_find(wm, open) : NULL;
    if (win != NULL && win->session == s_login)
    {
        (void)sx_wm_raise(wm, open);
        return;
    }
    if (win != NULL)
    {
        close_window(wm, open);
    }
    if (console_ending())
    {
        SDL_Log("console: not opened (the console window before it is still ending)");
        return;
    }
    if (terminal_open_as(wm, *next_number, true) != NULL)
    {
        (*next_number)++;
    }
    else
    {
        SDL_Log("console: not opened (no SINTRAN core, or terminal 1 has a session)");
    }
}

/* Start a native program by its name, in the log-in session the desktop shows. Its number, 0
 * when refused. */
static uint32_t start_native(const SxNativeProgram *program, const char *args)
{
    char why[256] = "";
    const SxProgramWhere where = {.user = login_user_name(), .session = s_login};
    const uint32_t number =
        sx_program_start(s_subsystems, &where, program->name, args, why, sizeof why);
    if (number == 0)
    {
        SDL_Log("%s", why);
    }
    return number;
}

/* The file browser, a native program drawn by the desktop, in the log-in session
 * shown (src/docs/plan-native-apps.md). */
static void menu_file_browser(SxWm *wm, int *next_number)
{
    (void)next_number;
    FilesWin *fw = SDL_calloc(1, sizeof *fw);
    if (fw == NULL)
    {
        return;
    }
    fw->number = start_native(sx_files_program(), "");
    fw->files = sx_native_instance(s_subsystems, fw->number);
    if (fw->files == NULL)
    {
        SDL_free(fw);
        return;
    }
    char title[SX_WM_TITLE_MAX + 1];
    (void)snprintf(title, sizeof title, "Files - %s", sx_files_user(fw->files));
    sx_menubar_init(&fw->bar, FILES_MENUS, SDL_arraysize(FILES_MENUS));
    const int id = sx_wm_open(wm, title, SX_CONTENT_FILES, fw, FILES_BASE_W, FILES_BASE_H, 1.0f,
                              s_login);
    if (id < 0)
    {
        (void)sx_program_closed(s_subsystems, fw->number); /* just started: it is there */
        SDL_free(fw);
        return;
    }
    (void)sx_wm_set_bar(wm, id, sx_menubar_h());
}

/* Close the file browsers that were asked to end (sx_program_stop). */
static void files_close_stopped(SxWm *wm)
{
    for (size_t i = wm->count; i > 0; i--)
    {
        const SxWindow *win = &wm->windows[i - 1];
        if (win->kind == SX_CONTENT_FILES &&
            sx_program_stopping(s_subsystems, ((const FilesWin *)win->content)->number))
        {
            close_window(wm, win->id);
        }
    }
}

/* The window call demo, a native program on a thread of its own. */
static void menu_window_demo(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_windemo_program(), "");
}

/* The drawing demo, a native program on a thread of its own. */
static void menu_drawing_demo(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_drawdemo_program(), "");
}

/* The text editor, a native program on a thread of its own; spec "": a new text. */
static void editor_open(const char *spec)
{
    (void)start_native(sx_editor_program(), spec);
}

static void menu_text_editor(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    editor_open("");
}

/* The subsystems for the desktop: the native programs are added. Returns false when there are
 * none (out of memory); programs cannot be started then. */
static bool subsystems_up(void)
{
    s_subsystems = sx_runner_subsystems(s_runner);
    if (s_subsystems == NULL)
    {
        char why[256] = "";
        s_subsystems = sx_subsystems_create(NULL);
        if (sx_subsystems_add(s_subsystems, sx_native_subsystem(), why, sizeof why) != 0)
        {
            SDL_Log("native programs: %s", why);
            return false;
        }
        sx_subsystems_set_procs(s_subsystems, s_procs);
    }
    s_panel_host = (SxControlPanelHost){.open_row = host_menu_open, .ctx = NULL};
    s_network_host = (SxNetworkHost){
        .runner = s_runner, .link_text = network_link_text, .ctx = NULL, .svc = &s_svc_host,
        .fa_service = SX_FA_SERVICE};
    s_keys_host = (SxKeysHost){.runner = s_runner,
                               .system_language = &s_language,
                               .changed = user_keys_changed,
                               .ctx = NULL};
    s_desk_host = (SxDesktopHost){.runner = s_runner, .changed = NULL, .ctx = NULL};
    return sx_native_add(s_subsystems, sx_files_program(), s_runner) == 0 &&
           sx_native_add(s_subsystems, sx_editor_program(), s_runner) == 0 &&
           sx_native_add(s_subsystems, sx_windemo_program(), NULL) == 0 &&
           sx_native_add(s_subsystems, sx_drawdemo_program(), NULL) == 0 &&
           sx_native_add(s_subsystems, sx_notice_program(), NULL) == 0 &&
           sx_native_add(s_subsystems, sx_logout_question_program(), &s_logout.answer) == 0 &&
           sx_native_add(s_subsystems, sx_shutdown_question_program(), &s_shutdown.answer) == 0 &&
           sx_native_add(s_subsystems, sx_service_question_program(), &s_svc_ask.answer) == 0 &&
           sx_native_add(s_subsystems, sx_services_tool_program(), &s_svc_host) == 0 &&
           sx_native_add(s_subsystems, sx_users_tool_program(), s_runner) == 0 &&
           sx_native_add(s_subsystems, sx_terminals_tool_program(), s_runner) == 0 &&
           sx_native_add(s_subsystems, sx_drives_tool_program(), s_runner) == 0 &&
           sx_native_add(s_subsystems, sx_inspector_program(), s_runner) == 0 &&
           sx_native_add(s_subsystems, sx_network_tool_program(), &s_network_host) == 0 &&
           sx_native_add(s_subsystems, sx_time_tool_program(), s_runner) == 0 &&
           sx_native_add(s_subsystems, sx_help_tool_program(), NULL) == 0 &&
           sx_native_add(s_subsystems, sx_control_panel_program(), &s_panel_host) == 0 &&
           sx_native_add(s_subsystems, sx_vm_tool_program(), s_runner) == 0 &&
           sx_native_add(s_subsystems, sx_keyboard_tool_program(), &s_keys_host) == 0 &&
           sx_native_add(s_subsystems, sx_desktop_tool_program(), &s_desk_host) == 0 &&
           sx_native_add(s_subsystems, sx_keys_tool_program(), &s_keys_host) == 0 &&
           sx_native_add(s_subsystems, sx_key_list_program(), &s_keys_host) == 0 &&
           sx_native_add(s_subsystems, sx_about_tool_program(), NULL) == 0;
}

/* The About text's filler (sysinfo.h sx_sysinfo_set_live), on the asking thread. */
static void sysinfo_fill(void *ctx, SxSysinfoLive *live)
{
    (void)ctx;
    if (sx_about_live(s_runner, live) != 0)
    {
        return;
    }
    live->windows = (size_t)SDL_GetAtomicInt(&s_window_count);
    for (int g = 0; g < SX_TASK_GROUPS; g++)
    {
        live->tasks[g] = sx_tasks_count(s_tasks, (SxTaskGroup)g);
    }
    live->filled = 1;
}

/* The task lines of the machines: one a subsystem that has any. */
static int s_machine_lines[SX_SUBSYSTEMS_MAX];

static void machine_lines_add(void)
{
    const SxSubsystem *sub;
    for (size_t i = 0; (sub = sx_subsystems_at(s_subsystems, i)) != NULL; i++)
    {
        s_machine_lines[i] = -1;
        if (sub->places > 0)
        {
            char name[SX_TASK_NAME_MAX + 1];
            char what[64];
            (void)snprintf(name, sizeof name, "%s machine", sub->name);
            (void)snprintf(what, sizeof what,
                           (sub->places == 1) ? "%s, one program at a time" : "%s, %u programs",
                           sub->engine, sub->places);
            s_machine_lines[i] = sx_tasks_add(s_tasks, SX_TASK_SYSTEM, name, "", what, 0);
        }
    }
}

static void machine_lines_remove(void)
{
    for (size_t i = 0; i < SX_SUBSYSTEMS_MAX; i++)
    {
        (void)sx_tasks_remove(s_tasks, s_machine_lines[i]); /* 0 or -1: there is none */
    }
}

/* Take the subsystems and the runner down. No program may be running. */
static void subsystems_down(void)
{
    if (s_runner == NULL)
    {
        sx_subsystems_destroy(s_subsystems);
    }
    s_subsystems = NULL;
    sx_tad_destroy(sx_runner_tad(s_runner)); /* NULL runner or none: nothing */
    sx_runner_set_tad(s_runner, NULL);
    sx_batch_stop(); /* the batch sessions use the runner */
    sx_runner_destroy(s_runner);
    s_runner = NULL;
    sx_console_destroy(s_console1); /* after the runner: its terminal-1 output used it */
    s_console1 = NULL;
}

/* A program the file browser asked for: a new terminal that types its name. */
static void start_in_terminal(SxWm *wm, int *next_number, const char *program)
{
    Terminal *t = terminal_open(wm, *next_number);
    if (t == NULL)
    {
        return;
    }
    (*next_number)++;
    for (const char *p = program; *p != '\0'; p++)
    {
        (void)sx_console_put_key(t->con, (uint16_t)(unsigned char)*p);
    }
    (void)sx_console_put_key(t->con, '\r');
}

static void menu_task_manager(SxWm *wm, int *next_number)
{
    (void)next_number;
    tasks_open(wm);
}

/* Services, SYSTEM's tool for the services (services_tool.h); its menu row is SYSTEM's only. */
static void menu_services(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_services_tool_program(), "");
}

/* Users, SYSTEM's tool for the users (users_tool.h): CREATE-USER, DELETE-USER and
 * GIVE-USER-SPACE as typed at the @ prompt; its menu row is SYSTEM's only. */
static void menu_users(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_users_tool_program(), "");
}

/* About sintranx, any user's window on what this sintranx is (about_tool.h, PLAN J7). */
static void menu_about(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_about_tool_program(), "");
}

/* Disc drives, any user's window that changes floppies and disc images (drives_tool.h). */
static void menu_disc_drives(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_drives_tool_program(), "");
}

/* Terminals, any user's window on the terminals (terminals_tool.h, PLAN J5). */
static void menu_terminals(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_terminals_tool_program(), "");
}

/* Inspector, SYSTEM's read-only window on ndmonlib's records (inspector.h, PLAN O10); its menu
 * row is SYSTEM's only. */
static void menu_inspector(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_inspector_program(), "");
}

/* Network, any user's read-only window on the XMSG network (network_tool.h, PLAN J2). */
static void menu_network(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_network_tool_program(), "");
}

/* Time & date, any user's read-only window on SINTRAN's clock (time_tool.h, PLAN J5). */
static void menu_time_date(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_time_tool_program(), "");
}

/* Virtual machines, SYSTEM's VM manager (vm_tool.h); its menu row is SYSTEM's only. The VM
 * engine is not built: the window defines machines, Start and Stop say so. */
static void menu_virtual_machines(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_vm_tool_program(), "");
}

/* Desktop settings, any user's window for the own desktop colours (desktop_tool.h, PLAN J5). */
static void menu_desktop_settings(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_desktop_tool_program(), "");
}

/* Keyboard, any user's window for the own keyboard layout (keys_tool.h, PLAN J5). */
static void menu_keyboard(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_keyboard_tool_program(), "");
}

/* Keyboard keys, any user's window for the own ALT keys (keys_tool.h). */
static void menu_keyboard_keys(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_keys_tool_program(), "");
}

/* Key list, every TDV 2200 key and the PC keys that send it (keys_tool.h). */
static void menu_key_list(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_key_list_program(), "");
}

/* SINTRAN help, any user's window: the commands and their descriptions (help_tool.h). */
/* Control Panel, any user's window with an area a button (control_panel.h); the areas for
 * SYSTEM only are refused there by the start menu's own rule (menu_open_from_mcp). */
static void menu_control_panel(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    (void)start_native(sx_control_panel_program(), "");
}

static void menu_sintran_help(SxWm *wm, int *next_number)
{
    (void)next_number;
    /* One at a time (its row's most = 1): the open one is brought to the front. */
    for (size_t i = 0; wm != NULL && i < wm->count; i++)
    {
        if (wm->windows[i].kind == SX_CONTENT_PROGRAM && wm->windows[i].session == s_login &&
            SDL_strcmp(wm->windows[i].title, "SINTRAN help") == 0)
        {
            (void)sx_wm_raise(wm, wm->windows[i].id);
            return;
        }
    }
    (void)start_native(sx_help_tool_program(), "");
}

/* The rows for the log-in session. */
static void menu_lock(SxWm *wm, int *next_number)
{
    char why[256] = "";
    (void)next_number;
    (void)desktop_lock(wm, why, sizeof why);
}

static void menu_change_password(SxWm *wm, int *next_number)
{
    (void)wm;
    (void)next_number;
    page_show_password(PAGE_CHANGE, "Change password");
}

static void menu_logout(SxWm *wm, int *next_number)
{
    (void)next_number;
    logout_begin(wm);
}

static void menu_shutdown(SxWm *wm, int *next_number)
{
    (void)next_number;
    shutdown_want(wm);
}

/* The start menu, top to bottom: one row a program sintranx can open. A new program (the file
 * browser next, src/docs/PLAN.md) is one more row here; the window manager only shows the
 * labels, and a click calls the row's open function. */
typedef struct
{
    const char *label;
    void (*open)(SxWm *wm, int *next_number);
    bool line_above; /* a dividing line above it */
    bool admin_only; /* shown only to SX_SERVICES_ADMIN */
} MenuEntry;

static const MenuEntry MENU[] = {
    {"New terminal", menu_new_terminal, false, false},
    {"File browser", menu_file_browser, false, false},
    {"Text editor", menu_text_editor, false, false},
    {"Window demo", menu_window_demo, false, false},
    {"Drawing demo", menu_drawing_demo, false, false},
    {"Task manager", menu_task_manager, false, false},
    {"Control Panel", menu_control_panel, false, false},
    {"Services", menu_services, false, true},
    {"Users", menu_users, false, true},
    {"Terminals", menu_terminals, false, false},
    {"Disc drives", menu_disc_drives, false, false},
    {"Network", menu_network, false, false},
    {"Time & date", menu_time_date, false, false},
    {"Inspector", menu_inspector, false, true},
    {"Virtual machines", menu_virtual_machines, false, true},
    {"Desktop settings", menu_desktop_settings, false, false},
    {"Keyboard", menu_keyboard, false, false},
    {"Keyboard keys", menu_keyboard_keys, false, false},
    {"Key list", menu_key_list, false, false},
    {"SINTRAN help", menu_sintran_help, false, false},
    {"About sintranx", menu_about, false, false},
    {"System tools", NULL, true, false}, /* a heading: no action (wm has no sub-menus) */
    {"Console", menu_console, false, false},
    {"Change password", menu_change_password, true, false},
    {"Lock", menu_lock, false, false},
    {"Logout", menu_logout, false, false},
    {"Shutdown", menu_shutdown, false, false},
};
#define MENU_COUNT (sizeof MENU / sizeof MENU[0])
_Static_assert(MENU_COUNT <= SX_WM_MENU_MAX, "the start menu holds SX_WM_MENU_MAX rows");

/* The menu's shown rows: which MENU entry each is. */
static size_t s_menu_rows[MENU_COUNT];
static size_t s_menu_count;

/* A shown start menu row that is a heading (no program to open). */
static bool menu_row_is_heading(size_t row)
{
    return row < s_menu_count && MENU[s_menu_rows[row]].open == NULL;
}

/* The start menu for the desktop's user: rows for SYSTEM only are left out for the others. */
static void menu_up(SxWm *wm)
{
    const char *labels[MENU_COUNT];
    bool lines[MENU_COUNT];
    const bool admin = s_login != 0 && SDL_strcasecmp(login_user_name(), SX_SERVICES_ADMIN) == 0;
    s_menu_count = 0;
    for (size_t i = 0; i < MENU_COUNT; i++)
    {
        if (MENU[i].admin_only && !admin)
        {
            continue;
        }
        labels[s_menu_count] = MENU[i].label;
        lines[s_menu_count] = MENU[i].line_above;
        s_menu_rows[s_menu_count++] = i;
    }
    sx_wm_set_menu(wm, labels, s_menu_count, lines);
}

/* UI thread: a start menu row by its label, as a click on it in the menu (menu_up's rule: the
 * rows for SYSTEM only are refused for everybody else). */
static int menu_open_from_mcp(SxWm *wm, int *next_number, const UiRequest *r)
{
    if (s_login == 0)
    {
        (void)snprintf(r->out, r->outn, "nobody is logged in on the desktop");
        return -1;
    }
    size_t row = 0;
    while (row < MENU_COUNT && SDL_strcasecmp(MENU[row].label, r->name) != 0)
    {
        row++;
    }
    if (row == MENU_COUNT)
    {
        (void)snprintf(r->out, r->outn, "no start menu row is called %s", r->name);
        return -1;
    }
    if (MENU[row].admin_only && SDL_strcasecmp(login_user_name(), SX_SERVICES_ADMIN) != 0)
    {
        (void)snprintf(r->out, r->outn, "only %s may open %s; %s is logged in", SX_SERVICES_ADMIN,
                       MENU[row].label, login_user_name());
        return -1;
    }
    if (MENU[row].open == NULL)
    {
        (void)snprintf(r->out, r->outn, "%s is a heading of the start menu, not a program",
                       MENU[row].label);
        return -1;
    }
    MENU[row].open(wm, next_number);
    (void)snprintf(r->out, r->outn, "opened %s", MENU[row].label);
    return 0;
}

/* The 175B bits for the keyboard's modifier keys. */
static uint16_t win_modifiers(SDL_Keymod mod)
{
    return (uint16_t)((((mod & SDL_KMOD_SHIFT) != 0) ? SX_WIN_MOD_SHIFT : 0u) |
                      (((mod & SDL_KMOD_CTRL) != 0) ? SX_WIN_MOD_CTRL : 0u) |
                      (((mod & SDL_KMOD_ALT) != 0) ? SX_WIN_MOD_ALT : 0u));
}

/* The 175B bit for an SDL mouse button, 0 for one the call does not have. */
static uint16_t win_button(Uint8 button)
{
    switch (button)
    {
    case SDL_BUTTON_LEFT:
        return SX_WIN_BUTTON_LEFT;
    case SDL_BUTTON_RIGHT:
        return SX_WIN_BUTTON_RIGHT;
    case SDL_BUTTON_MIDDLE:
        return SX_WIN_BUTTON_MIDDLE;
    default:
        return 0;
    }
}

/* An item chosen in the menu bar of a task manager or file browser window. */
static void bar_chosen(SxWm *wm, int *next_number, int id, int menu, int item)
{
    const SxWindow *win = sx_wm_find(wm, id);
    if (win == NULL)
    {
        return;
    }
    if (win->kind == SX_CONTENT_TASKS)
    {
        if (menu == TASKS_MENU_FILE && item == 0)
        {
            close_window(wm, id);
        }
        else if (menu == TASKS_MENU_PROGRAM && item == 0)
        {
            tasks_end(wm, win);
        }
        return;
    }
    if (win->kind != SX_CONTENT_FILES || menu != 0)
    {
        return;
    }
    if (item == 1)
    {
        close_window(wm, id);
        return;
    }
    SxFilesAction act;
    sx_files_open_chosen(((const FilesWin *)win->content)->files, &act);
    if (act.kind == SX_FILES_START_PROGRAM)
    {
        start_in_terminal(wm, next_number, act.program);
    }
    else if (act.kind == SX_FILES_EDIT)
    {
        editor_open(act.program);
    }
}

/* Hand the mouse to a program window; x, y on the desktop. */
static void program_mouse(const SxWindow *win, SxWinEventKind kind, int x, int y, uint16_t bits)
{
    const SxRect rc = sx_wm_content_rect(win);
    sx_win_mouse(s_win, (uint32_t)(uintptr_t)win->content, kind, x - rc.x, y - rc.y, bits);
}

/* A press on the contents of a program window under the mouse, if it is one. */
static void program_press(SxWm *wm, int x, int y, Uint8 button)
{
    const SxHit hit = sx_wm_hit(wm, x, y);
    const SxWindow *win = (hit.kind == SX_HIT_CONTENT) ? sx_wm_find(wm, hit.window_id) : NULL;
    const uint16_t bit = win_button(button);
    if (win == NULL || win->kind != SX_CONTENT_PROGRAM || bit == 0)
    {
        return;
    }
    const SxRect rc = sx_wm_content_rect(win);
    if (x >= rc.x && x < rc.x + rc.w && y >= rc.y && y < rc.y + rc.h)
    {
        s_mouse_window = win->id;
        program_mouse(win, SX_WIN_EV_MOUSE_DOWN, x, y,
                      (uint16_t)(bit | win_modifiers(SDL_GetModState())));
    }
}

/* The mouse moved: the window that got the press, else the program window under it. */
static void program_move(SxWm *wm, int x, int y, SDL_MouseButtonFlags held)
{
    const SxHit hit = sx_wm_hit(wm, x, y);
    const int under = (hit.kind == SX_HIT_CONTENT) ? hit.window_id : -1;
    const SxWindow *win = sx_wm_find(wm, (s_mouse_window >= 0) ? s_mouse_window : under);
    if (win != NULL && win->kind == SX_CONTENT_PROGRAM)
    {
        const unsigned bits = (((held & SDL_BUTTON_LMASK) != 0) ? SX_WIN_BUTTON_LEFT : 0u) |
                              (((held & SDL_BUTTON_RMASK) != 0) ? SX_WIN_BUTTON_RIGHT : 0u) |
                              (((held & SDL_BUTTON_MMASK) != 0) ? SX_WIN_BUTTON_MIDDLE : 0u);
        program_mouse(win, SX_WIN_EV_MOUSE_MOVE, x, y,
                      (uint16_t)(bits | win_modifiers(SDL_GetModState())));
    }
}

/* A button was released: the window that got the press is told. */
static void program_release(SxWm *wm, int x, int y, Uint8 button)
{
    const SxWindow *win = sx_wm_find(wm, s_mouse_window);
    const uint16_t bit = win_button(button);
    if (win != NULL && bit != 0)
    {
        program_mouse(win, SX_WIN_EV_MOUSE_UP, x, y,
                      (uint16_t)(bit | win_modifiers(SDL_GetModState())));
    }
    if (SDL_GetMouseState(NULL, NULL) == 0)
    {
        s_mouse_window = -1;
    }
}

/* The wheel over a terminal window's content moves its view through the lines that rolled off
 * the top (sx_console_scroll_view), three lines a step. Returns true when it was a terminal. */
static bool terminal_wheel(SxWm *wm, const SDL_MouseWheelEvent *e)
{
    const SxHit hit = sx_wm_hit(wm, (int)e->mouse_x, (int)e->mouse_y);
    const SxWindow *win = (hit.kind == SX_HIT_CONTENT) ? sx_wm_find(wm, hit.window_id) : NULL;
    if (win == NULL || win->kind != SX_CONTENT_TERMINAL)
    {
        return false;
    }
    const int steps = (e->direction == SDL_MOUSEWHEEL_FLIPPED) ? -e->integer_y : e->integer_y;
    if (steps != 0)
    {
        Terminal *t = win->content;
        (void)sx_console_scroll_view(t->con, steps * 3); /* wheel up: back */
    }
    return true;
}

/* The wheel over a program window's content. */
static void program_wheel(SxWm *wm, const SDL_MouseWheelEvent *e)
{
    const int x = (int)e->mouse_x;
    const int y = (int)e->mouse_y;
    const SxHit hit = sx_wm_hit(wm, x, y);
    const SxWindow *win = (hit.kind == SX_HIT_CONTENT) ? sx_wm_find(wm, hit.window_id) : NULL;
    const int steps = (e->direction == SDL_MOUSEWHEEL_FLIPPED) ? -e->integer_y : e->integer_y;
    if (win != NULL && win->kind == SX_CONTENT_PROGRAM && steps != 0)
    {
        const SxRect rc = sx_wm_content_rect(win);
        sx_win_wheel(s_win, (uint32_t)(uintptr_t)win->content, x - rc.x, y - rc.y, steps);
    }
    else if (win != NULL && win->kind == SX_CONTENT_TASKS && steps != 0)
    {
        tasks_scroll(wm, win, -3 * steps); /* three rows a step, up for a step away */
    }
    else if (win != NULL && win->kind == SX_CONTENT_FILES)
    {
        sx_files_wheel(((FilesWin *)win->content)->files, sx_wm_content_rect(win), x, y, steps);
    }
}

/* The 175B key code for a key without a character, 0 for none. */
static uint16_t win_key(SDL_Keycode k)
{
    switch (k)
    {
    case SDLK_UP:
        return SX_WIN_KEY_UP;
    case SDLK_DOWN:
        return SX_WIN_KEY_DOWN;
    case SDLK_LEFT:
        return SX_WIN_KEY_LEFT;
    case SDLK_RIGHT:
        return SX_WIN_KEY_RIGHT;
    case SDLK_HOME:
        return SX_WIN_KEY_HOME;
    case SDLK_END:
        return SX_WIN_KEY_END;
    case SDLK_PAGEUP:
        return SX_WIN_KEY_PAGE_UP;
    case SDLK_PAGEDOWN:
        return SX_WIN_KEY_PAGE_DOWN;
    case SDLK_INSERT:
        return SX_WIN_KEY_INSERT;
    case SDLK_DELETE:
        return SX_WIN_KEY_DELETE;
    default:
        return (k >= SDLK_F1 && k <= SDLK_F12) ? (uint16_t)(SX_WIN_KEY_F1 + (k - SDLK_F1)) : 0;
    }
}

/* The front window when it is a program's: its handle, else 0. */
static uint32_t program_focused(SxWm *wm)
{
    const SxWindow *win = sx_wm_focused(wm);
    return (win != NULL && win->kind == SX_CONTENT_PROGRAM) ? (uint32_t)(uintptr_t)win->content
                                                            : 0;
}

/* Typed text (UTF-8) for a program window: one event a character; a character that ISO 8859-1
 * does not have gives none (window-call-design.md section 17). */
static void program_text(uint32_t window, const char *utf8)
{
    for (Uint32 c = SDL_StepUTF8(&utf8, NULL); c != 0; c = SDL_StepUTF8(&utf8, NULL))
    {
        if (c <= 0xFFu)
        {
            sx_win_key(s_win, window, 0, (uint16_t)c, win_modifiers(SDL_GetModState()));
        }
    }
}

/* Open a terminal's on-screen keyboard, or bring the open one to the front. Its own small
 * window, as wide as the terminal at the default scale, that never takes the keyboard. */
static void keyboard_open(SxWm *wm, const SxWindow *term_win)
{
    Terminal *t = (term_win != NULL && term_win->kind == SX_CONTENT_TERMINAL)
                      ? (Terminal *)term_win->content
                      : NULL;
    if (t == NULL || sx_console_model(t->con) != RT_MODEL_TDV2200)
    {
        return; /* rt_vkeyboard.h: the keyboard of a TDV 2200 only */
    }
    if (t->keyboard_window != 0)
    {
        (void)sx_wm_raise(wm, t->keyboard_window);
        return;
    }
    KeyboardWin *kw = SDL_calloc(1, sizeof *kw);
    if (kw == NULL)
    {
        return;
    }
    kw->term = t;
    int w = 0;
    int h = 0;
    rt_vk_render_size(100, &w, &h);
    const float scale = SDL_clamp((TERM_BASE_W * TERM_DEF_SCALE) / (float)w,
                                  RT_VK_PERCENT_MIN / 100.0f, RT_VK_PERCENT_MAX / 100.0f);
    char title[SX_WM_TITLE_MAX + 1];
    (void)snprintf(title, sizeof title, "KEYBOARD TERM %d", t->number);
    const int id = sx_wm_open(wm, title, SX_CONTENT_KEYBOARD, kw, w, h, scale, term_win->session);
    if (id < 0)
    {
        SDL_free(kw);
        return;
    }
    (void)sx_wm_set_no_focus(wm, id, true);
    t->keyboard_window = id;
}

/* A click on an on-screen keyboard: the key under the mouse is shown held and pressed
 * (sx_console_vk_press: at the @ prompt the line editor's keys, while a program runs the bytes
 * the TDV sends). */
static void keyboard_click(const SxWindow *win, int x, int y)
{
    KeyboardWin *kw = win->content;
    const SxRect rc = sx_wm_content_rect(win);
    if (kw->term == NULL || rc.w <= 0 || rc.h <= 0 || kw->pix_w <= 0)
    {
        return;
    }
    /* From the window's pixels to the drawing's: the texture is stretched over the contents. */
    const int px = ((x - rc.x) * kw->pix_w) / rc.w;
    const int py = ((y - rc.y) * kw->pix_h) / rc.h;
    const int index = rt_vk_render_at(kw->percent, px, py);
    if (index >= 0)
    {
        kw->term->keyboard.held = index + 1;
        (void)sx_console_vk_press(kw->term->con, &kw->term->keyboard, index);
    }
}

/* The mouse button is up: no key of any on-screen keyboard is held. */
static void keyboards_release(SxWm *wm)
{
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *win = &wm->windows[i];
        if (win->kind == SX_CONTENT_KEYBOARD && ((KeyboardWin *)win->content)->term != NULL)
        {
            ((KeyboardWin *)win->content)->term->keyboard.held = 0;
        }
    }
}

/* Once a frame: close the keyboard windows whose terminal has ended (keyboard_orphan). */
static void keyboards_sync(SxWm *wm)
{
    for (size_t i = wm->count; i > 0; i--)
    {
        const SxWindow *win = &wm->windows[i - 1];
        if (win->kind == SX_CONTENT_KEYBOARD && ((KeyboardWin *)win->content)->term == NULL)
        {
            close_window(wm, win->id);
        }
    }
}

static void mouse_down(SxWm *wm, int x, int y, int clicks, int *next_number)
{
    SxHit hit = sx_wm_mouse_down(wm, x, y, clicks);
    if (hit.kind == SX_HIT_WINDOW_MENU)
    {
        terminal_menu_toggle(wm, hit.window_id);
    }
    else if (hit.kind == SX_HIT_POPUP_ITEM)
    {
        const SxWindow *win = sx_wm_find(wm, hit.window_id);
        if (hit.item >= 0 && win != NULL && win->kind == SX_CONTENT_TERMINAL)
        {
            if ((size_t)hit.item == EMULATION_COUNT)
            {
                (void)console_login_start((Terminal *)win->content);
            }
            else
            {
                (void)terminal_set_emulation(wm, (Terminal *)win->content, (size_t)hit.item);
            }
        }
    }
    else if (hit.kind == SX_HIT_MENU_ITEM && hit.item >= 0 && (size_t)hit.item < s_menu_count)
    {
        if (MENU[s_menu_rows[hit.item]].open != NULL) /* NULL: a heading */
        {
            MENU[s_menu_rows[hit.item]].open(wm, next_number);
        }
    }
    else if (hit.kind == SX_HIT_CLOSE)
    {
        const SxWindow *win = sx_wm_find(wm, hit.window_id);
        if (win != NULL && win->kind == SX_CONTENT_PROGRAM)
        {
            /* The program owns its window: it gets a CLOSE event and decides. */
            sx_win_close_box(s_win, (uint32_t)(uintptr_t)win->content);
        }
        else
        {
            close_window(wm, hit.window_id);
        }
    }
    else if (hit.kind == SX_HIT_KEYBOARD)
    {
        keyboard_open(wm, sx_wm_find(wm, hit.window_id));
    }
    else if (hit.kind == SX_HIT_CONTENT)
    {
        SxWindow *win = sx_wm_find(wm, hit.window_id);
        SxMenuBar *bar = window_bar(wm, win);
        int menu = -1;
        int item = -1;
        if (bar != NULL && sx_menubar_press(bar, sx_wm_bar_rect(win), x, y, &menu, &item))
        {
            if (item >= 0)
            {
                bar_chosen(wm, next_number, win->id, menu, item);
            }
        }
        else if (win != NULL && win->kind == SX_CONTENT_KEYBOARD)
        {
            keyboard_click(win, x, y);
        }
        else if (win != NULL && win->kind == SX_CONTENT_PROGRAM)
        {
            const SxRect rc = sx_wm_content_rect(win);
            sx_win_click(s_win, (uint32_t)(uintptr_t)win->content, x - rc.x, y - rc.y, clicks,
                         win_modifiers(SDL_GetModState()));
        }
        else if (win != NULL && win->kind == SX_CONTENT_TASKS)
        {
            tasks_click(wm, win, x, y);
        }
        else if (win != NULL && win->kind == SX_CONTENT_FILES)
        {
            SxFilesAction act;
            sx_files_click(((FilesWin *)win->content)->files, sx_wm_content_rect(win), x, y,
                           clicks, &act);
            if (act.kind == SX_FILES_START_PROGRAM)
            {
                start_in_terminal(wm, next_number, act.program);
            }
            else if (act.kind == SX_FILES_EDIT)
            {
                editor_open(act.program);
            }
        }
    }
}

/* The desktop id of a program's first window that is not a question box, other than except;
 * 0 none. */
static int program_window(const SxWm *wm, uint32_t owner, int except)
{
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *win = &wm->windows[i];
        if (win->kind == SX_CONTENT_PROGRAM && win->id != except && !win->question &&
            !win->system_box && sx_win_owner(s_win, (uint32_t)(uintptr_t)win->content) == owner)
        {
            return win->id;
        }
    }
    return 0;
}

/* Program windows (MON 175B): show the ones opened since the last frame, close the ones closed
 * or released. Runs on the UI thread once a frame. */
static void win_sync(SxWm *wm)
{
    if (SDL_CompareAndSwapAtomicInt(&s_keys_changed, 1, 0))
    {
        user_keys_read(wm);
    }
    SxWinNew n;
    while (sx_win_next_new(s_win, &n))
    {
        SxProcInfo p;
        const uint32_t session = (sx_proc_info(s_procs, n.owner, &p) == 0) ? p.session : 0;
        const int id = sx_wm_open(wm, n.title, SX_CONTENT_PROGRAM, (void *)(uintptr_t)n.handle,
                                  n.w, n.h, 1.0f, session);
        if (id >= 0)
        {
            (void)sx_wm_set_boxes(wm, id, (n.flags & SX_WIN_FLAG_MINIMISE) != 0,
                                  (n.flags & SX_WIN_FLAG_MAXIMISE) != 0,
                                  (n.flags & SX_WIN_FLAG_NO_CLOSE) == 0);
            if ((n.flags & SX_WIN_FLAG_RESIZABLE) != 0)
            {
                (void)sx_wm_set_resizable(wm, id, SX_WIN_MIN_SIZE, SX_WIN_MIN_SIZE,
                                          SX_WIN_MAX_SIZE, SX_WIN_MAX_SIZE);
            }
            if ((n.flags & (SX_WIN_FLAG_QUESTION | SX_WIN_FLAG_SYSTEM)) != 0)
            {
                (void)sx_wm_set_box(wm, id, program_window(wm, n.owner, id),
                                    (n.flags & SX_WIN_FLAG_SYSTEM) != 0);
            }
            /* A program that changes the whole system (the Services tool): its windows wear
             * the system band too. Decided by its row here, not by a flag the program sets. */
            if (sx_native_is_system(s_subsystems, n.owner))
            {
                (void)sx_wm_set_system_band(wm, id, true);
            }
        }
        sx_win_set_shown(s_win, n.handle, id); /* id < 0: no room; the program's window stays unseen */
    }
    for (int id = sx_win_next_gone(s_win); id >= 0; id = sx_win_next_gone(s_win))
    {
        (void)sx_wm_close(wm, id);
    }
    SxWinChange c;
    while (sx_win_next_change(s_win, &c))
    {
        if (c.title_changed)
        {
            (void)sx_wm_set_title(wm, c.wm_id, c.title);
        }
        if (c.moved)
        {
            /* Refused while maximised: the size on screen goes back to the program below. */
            (void)sx_wm_move_resize(wm, c.wm_id, c.x, c.y, c.w, c.h);
        }
        if (c.shown_changed)
        {
            (void)sx_wm_set_hidden(wm, c.wm_id, !c.shown);
        }
    }
    for (size_t i = 0; i < wm->count; i++)
    {
        const SxWindow *win = &wm->windows[i];
        if (win->kind == SX_CONTENT_PROGRAM)
        {
            sx_win_resized(s_win, (uint32_t)(uintptr_t)win->content, win->base_w, win->base_h);
        }
    }
    sx_win_focus(s_win, program_focused(wm));
    sx_win_run_edits(s_win);
    sx_win_sweep_pictures(s_win);
}

/* The host's clipboard for text elements; this thread runs SDL's video. */
static void clipboard_up(void)
{
    const SxWinClipboard clipboard = sx_clip_sdl();
    sx_win_set_clipboard(s_win, &clipboard);
    sx_win_clipboard_has(s_win, SDL_HasClipboardText());
}

/* While a log-out or a shutdown waits: keys and typed text reach only a window that reacts (a
 * question it waits on, or its program's window); Esc elsewhere ends the log-out or shutdown.
 * True: the event is taken here. */
static bool locked_event(const SDL_Event *ev, SxWm *wm)
{
    if (ev->type != SDL_EVENT_KEY_DOWN && ev->type != SDL_EVENT_TEXT_INPUT)
    {
        return false;
    }
    if (sx_wm_reacts(wm, sx_wm_focused(wm)))
    {
        return false;
    }
    if (ev->type == SDL_EVENT_KEY_DOWN && ev->key.key == SDLK_ESCAPE)
    {
        logout_forget();
        shutdown_forget(wm);
    }
    return true;
}

/* One SDL event. */
static void handle_event(const SDL_Event *ev, SxWm *wm, int *next_number)
{
    switch (ev->type)
    {
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_WHEEL:
        if (page_is_shown())
        {
            page_event(ev, wm);
            return;
        }
        break;
    default:
        break;
    }
    if (wm->locked && locked_event(ev, wm))
    {
        return;
    }
    switch (ev->type)
    {
    case SDL_EVENT_QUIT: /* the window's close box */
        shutdown_want(wm);
        break;
    case SDL_EVENT_WINDOW_RESIZED:
        sx_wm_resize_desktop(wm, ev->window.data1, ev->window.data2);
        sx_win_set_screen(s_win, ev->window.data1, ev->window.data2);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        program_press(wm, (int)ev->button.x, (int)ev->button.y, ev->button.button);
        terminal_press(wm, (int)ev->button.x, (int)ev->button.y, ev->button.button);
        if (ev->button.button == SDL_BUTTON_LEFT)
        {
            mouse_down(wm, (int)ev->button.x, (int)ev->button.y, (int)ev->button.clicks,
                       next_number);
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (!sx_wm_mouse_move(wm, (int)ev->motion.x, (int)ev->motion.y))
        {
            program_move(wm, (int)ev->motion.x, (int)ev->motion.y, ev->motion.state);
        }
        terminal_drag(wm, (int)ev->motion.x, (int)ev->motion.y);
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (!terminal_wheel(wm, &ev->wheel))
        {
            program_wheel(wm, &ev->wheel);
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        sx_wm_mouse_up(wm);
        keyboards_release(wm);
        program_release(wm, (int)ev->button.x, (int)ev->button.y, ev->button.button);
        if (ev->button.button == SDL_BUTTON_LEFT)
        {
            terminal_release(wm);
        }
        break;
    case SDL_EVENT_CLIPBOARD_UPDATE:
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        sx_win_clipboard_has(s_win, SDL_HasClipboardText());
        break;
    case SDL_EVENT_KEY_DOWN:
    {
        int b = key_byte(&ev->key);
        const uint32_t program = program_focused(wm);
        const uint16_t code = win_key(ev->key.key);
        if (program != 0 && (code != 0 || b >= 0))
        {
            sx_win_key(s_win, program, code, (uint16_t)((code != 0) ? 0 : b),
                       win_modifiers(ev->key.mod));
        }
        else if (program == 0 && sx_wm_focused(wm) != NULL &&
                 sx_wm_focused(wm)->kind == SX_CONTENT_TASKS)
        {
            tasks_key(wm, sx_wm_focused(wm), ev->key.key);
        }
        else if (program == 0)
        {
            terminal_key(wm, &ev->key, b);
        }
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        if (program_focused(wm) != 0)
        {
            program_text(program_focused(wm), ev->text.text);
            break;
        }
        terminal_text(wm, ev->text.text);
        break;
    default:
        break;
    }
}

/* The keyboard language of the terminal windows from (SYSTEM)KEYBOARD:SXCF; a refused file is
 * named in the log and the language stays Norwegian. NULL kernel: no SINTRAN core, Norwegian. */
static void keyboard_language_read(SxKernel *kernel)
{
    char why[256] = "";
    if (kernel != NULL && sx_keyboard_setting(kernel, &s_language, why, sizeof why) != 0)
    {
        SDL_Log("keyboard language Norwegian: %s", why);
    }
}

/* --user NAME [--password TEXT]: log in without the page. Returns false when refused. */
static bool desktop_start(SxWm *wm, int *next_number, const char *user, const char *password)
{
    char why[256] = "";
    const SxPasswordAnswer a = sx_password_check(s_runner, user, (password != NULL) ? password : "");
    if (!may_enter(a))
    {
        SDL_Log("--user %s: %s", user,
                (password == NULL) ? "not logged in: the user is not in USERS.JSON, or "
                                     "--password is needed"
                                   : refused_text(a));
        return false;
    }
    if (desktop_enter(wm, next_number, user, why, sizeof why) != 0)
    {
        SDL_Log("--user %s: %s", user, why);
        return false;
    }
    return true;
}

/* The environment variable that names the SINTRAN root folder when --root is not given. */
#define SX_ROOT_ENV "SINTRANX_ROOT"

/* The SINTRAN root folder: --root DIR, else the folder SX_ROOT_ENV names. NULL when neither names
 * one; an empty text counts as not given. There is no fallback to the current folder: a start in the
 * wrong place would write its settings there. SDL_getenv, not getenv: on Windows it gives the value
 * as UTF-8 (SDL_getenv.c), the encoding SDL gives main's arguments in. */
static const char *root_folder(int argc, char *argv[])
{
    const char *root = NULL;
    for (int i = 1; i + 1 < argc; i++)
    {
        if (SDL_strcmp(argv[i], "--root") == 0)
        {
            root = argv[i + 1];
        }
    }
    if (root == NULL || root[0] == '\0')
    {
        root = SDL_getenv(SX_ROOT_ENV);
    }
    return (root != NULL && root[0] != '\0') ? root : NULL;
}

/* --help: the options main reads, then the services' (services.h). On stdout, before SDL. */
static void print_help(void)
{
    (void)fputs("sintranx - SINTRAN III as a desktop program\n"
                "\n"
                "  --root DIR            the host folder that holds the SINTRAN files; without it,\n"
                "                        the folder the environment variable " SX_ROOT_ENV "\n"
                "                        names. One of the two must be given\n"
                "  --user NAME           log in as NAME at start (else the log-in page)\n"
                "  --password TEXT       the password for --user\n"
                "  --open ROW            run a start menu row at start\n"
                "  --mcp-port N          the MCP server on port N (0: any free one)\n"
                "  --mcp-address A       the MCP server on IPv4 address A (else 127.0.0.1;\n"
                "                        0.0.0.0 only in a closed virtual machine: no log-in)\n"
                "  --exit-after MS       end by itself after MS milliseconds\n"
                "  --size WxH            the desktop's size at start, pixels (else 1600x1000)\n"
                "  --mon-log [LEVEL]     every program run writes a monitor-call log, one file\n"
                "                        per run in <root>/MON-LOG (each call, its inputs and\n"
                "                        outputs, octal). With LEVEL 1-5 also ndmonlib's own\n"
                "                        log to stderr: 1 errors, 2 warnings, 3 each call,\n"
                "                        4 parameters, 5 data\n"
                "  --pointer MODE        the mouse pointer: auto (the system one, but our own\n"
                "                        when SDL makes no cursors or the video driver is\n"
                "                        kmsdrm), own (always our own), system (always the\n"
                "                        system one)\n",
                stdout);
    (void)fputs(sx_services_options_help(), stdout);
    (void)fputs("  --help, -h            this text\n", stdout);
}

/* The services the command line asks for (--start-service=NAME, --ssh): started at this boot,
 * their records not changed. Each refusal is logged by name; sintranx goes on. */
static void services_from_line(int argc, char *argv[])
{
    char names[SX_SERVICES_MAX][SX_SERVICE_NAME_MAX + 1];
    size_t n = 0;
    char why[256] = "";
    if (sx_services_options(argc, argv, names, SX_SERVICES_MAX, &n, why, sizeof why) != 0)
    {
        SDL_Log("%s", why);
        return;
    }
    for (size_t i = 0; i < n; i++)
    {
        if (sx_services_boot_once(s_services, names[i], why, sizeof why) != 0)
        {
            SDL_Log("--start-service=%s: refused: %s", names[i], why);
        }
    }
}

#ifdef SX_HAVE_XLINK
/* SxXlinkSetting.on_input: input from the other system wakes TADADM's thread (tad/tad.h sx_tad_wake). */
static void xlink_input_wakes_tad(void *ctx)
{
    sx_tad_wake((SxTad *)ctx);
}
#endif

int main(int argc, char *argv[])
{
    int desk_w = DESK_W;
    int desk_h = DESK_H;
    for (int i = 1; i < argc; i++)
    {
        /* --size with no WIDTHxHEIGHT after it: refused before anything starts */
        if (SDL_strcmp(argv[i], "--size") == 0 &&
            (i + 1 >= argc || !desk_size_parse(argv[i + 1], &desk_w, &desk_h)))
        {
            (void)fprintf(stderr, "sintranx: --size needs WIDTHxHEIGHT, 1 to %d each\n",
                          DESK_MAX);
            return 2;
        }
        if (SDL_strcmp(argv[i], "--help") == 0 || SDL_strcmp(argv[i], "-h") == 0)
        {
            print_help();
            return 0;
        }
        /* --pointer with a word that is not a mode: refused before anything starts */
        SxPointerMode checked = SX_POINTER_AUTO;
        if (SDL_strcmp(argv[i], "--pointer") == 0 &&
            (i + 1 >= argc || !sx_pointer_mode_parse(argv[i + 1], &checked)))
        {
            (void)fprintf(stderr, "sintranx: --pointer needs auto, own or system\n");
            return 2;
        }
    }
    /* The host folder that holds the SINTRAN files; none named: refused before anything starts. */
    const char *root = root_folder(argc, argv);
    if (root == NULL)
    {
        (void)fputs("sintranx: no SINTRAN root folder given (the folder that holds USERS.JSON and the\n"
                    "users' files). Use one of these two:\n"
                    "  the option:                sintranx --root <folder>\n"
                    "  the environment variable:  " SX_ROOT_ENV "=<folder>\n"
                    "When both are given, --root is used.\n",
                    stderr);
        return 2;
    }
    (void)signal(SIGINT, on_signal); /* before SDL, which would make them the close box */
    (void)signal(SIGTERM, on_signal);
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    if (!SDL_CreateWindowAndRenderer("sintranx", desk_w, desk_h, SDL_WINDOW_RESIZABLE, &win,
                                     &ren))
    {
        SDL_Log("window: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    s_win = sx_win_create();
    s_reaper = sx_reaper_create();
    s_logins = sx_logins_create();
    s_tasks = sx_tasks_create(s_logins);
    sx_inspect_set_tasks(s_tasks); /* the Inspector group Tasks (PLAN O10) */
    s_procs = sx_procs_create(s_win, s_tasks, s_logins); /* NULL when either is */
    if (s_procs == NULL)
    {
        SDL_Log("task list: %s", SDL_GetError());
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    const int ui_task = sx_tasks_add(s_tasks, SX_TASK_SYSTEM, "Desktop", "", "UI thread", 0);
    /* The kernel thread: every MON call will be queued to it (kernel.h). No CPU queues calls
     * yet; that comes with the run-one-program libraries from nd100x and nd500x. */
    SxKernel *kernel = sx_kernel_start();
    if (kernel == NULL)
    {
        SDL_Log("kernel thread: %s", SDL_GetError());
    }
    const int kernel_task =
        (kernel != NULL) ? sx_tasks_add(s_tasks, SX_TASK_SYSTEM, "Kernel", "", "MON call queue", 0)
                         : -1;
    /* --user NAME [--password TEXT]: log in at start. Without it: the log-in page. */
    const char *login_user = NULL;
    const char *open_row = NULL; /* --open: a start menu row run at start */
    const char *login_password = NULL;
    uint16_t mcp_port = SX_MCP_PORT; /* --mcp-port N: another port; 0: any free one (tests) */
    /* --mcp-address A: listen on A instead of 127.0.0.1 (the boot image's virtual machine,
     * reached through its host's port forward; the server has no password). */
    const char *mcp_address = "127.0.0.1";
    Uint64 exit_after_ms = 0; /* --exit-after MS: end by itself (the ctest run checks) */
    SxPointerMode pointer_mode = SX_POINTER_AUTO; /* --pointer MODE (pointer.h) */
    for (int i = 1; i + 1 < argc; i++)
    {
        if (SDL_strcmp(argv[i], "--user") == 0)
        {
            login_user = argv[i + 1];
        }
        else if (SDL_strcmp(argv[i], "--password") == 0)
        {
            login_password = argv[i + 1];
        }
        else if (SDL_strcmp(argv[i], "--open") == 0)
        {
            open_row = argv[i + 1];
        }
        else if (SDL_strcmp(argv[i], "--mcp-port") == 0)
        {
            mcp_port = (uint16_t)SDL_strtoul(argv[i + 1], NULL, 10);
        }
        else if (SDL_strcmp(argv[i], "--mcp-address") == 0)
        {
            mcp_address = argv[i + 1];
        }
        else if (SDL_strcmp(argv[i], "--exit-after") == 0)
        {
            exit_after_ms = SDL_strtoull(argv[i + 1], NULL, 10);
        }
        else if (SDL_strcmp(argv[i], "--pointer") == 0)
        {
            (void)sx_pointer_mode_parse(argv[i + 1], &pointer_mode); /* checked in main's start */
        }
    }
    /* The pointer: the system cursor where it shows, else our own drawn into each frame,
     * with the system one hidden so two never show (pointer.h). */
    const char *video_driver = SDL_GetCurrentVideoDriver();
    s_own_pointer = sx_pointer_own(pointer_mode, video_driver, SDL_GetDefaultCursor() != NULL);
    if (s_own_pointer)
    {
        (void)SDL_HideCursor();
    }
    char pointer_what[96];
    (void)snprintf(pointer_what, sizeof pointer_what, "UI thread; pointer: %s (video driver %s)",
                   s_own_pointer ? "own" : "system",
                   (video_driver != NULL) ? video_driver : "none");
    SDL_Log("pointer: %s (video driver %s)", s_own_pointer ? "own" : "system",
            (video_driver != NULL) ? video_driver : "none");
    (void)sx_tasks_set_what(s_tasks, ui_task, pointer_what);
    /* A test run pointed at the make-run root (SX_FORBIDDEN_ROOT, set by ctest) ends here,
     * loudly, before anything can be written there (BUGS S31). */
    char forbid_why[4352];
    if (sx_core_root_forbidden(root, forbid_why, sizeof forbid_why))
    {
        (void)fprintf(stderr, "sintranx: %s\n", forbid_why);
        if (kernel != NULL)
        {
            sx_kernel_stop(kernel);
        }
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 2;
    }
    /* The one SINTRAN core, on the kernel thread. */
    const bool core_up = (kernel != NULL) && (sx_core_start(kernel, root) == 0);
    if (kernel != NULL && !core_up)
    {
        SDL_Log("the SINTRAN core did not start");
    }
    const int core_task =
        core_up ? sx_tasks_add(s_tasks, SX_TASK_SYSTEM, "SINTRAN core", "", root, 0) : -1;
    /* The machines programs run on, set up as `nd100x --shell` has them. */
    char why[512] = "";
    s_runner = core_up ? sx_runner_create(kernel, root, why, sizeof why) : NULL;
    /* The About text (sysinfo.h): the live part. The program file's MD5 is worked out the first
     * time the text is asked for (sysinfo.c), not here: it held every start up (BUGS S102). */
    sx_sysinfo_set_live(sysinfo_fill, NULL);
    /* Terminal 1, the console, before any session: the windows get the other terminals. */
    s_console1 = (s_runner != NULL) ? sx_console_create() : NULL;
    sx_runner_set_console(s_runner, s_console1);
    /* --mon-log [LEVEL]: the monitor-call log of every program run (ndmonlib mon_call_log.h,
     * a file per run in <root>/MON-LOG); a LEVEL 1-5 after it also turns on ndmonlib's own
     * log to stderr (mon_log.h: errors, warnings, each call, parameters, data). It may be
     * the last argument, so it is looked for here and not in the loop of pairs above. */
    for (int i = 1; i < argc; i++)
    {
        if (SDL_strcmp(argv[i], "--mon-log") != 0)
        {
            continue;
        }
        sx_runner_set_mon_log(s_runner, true);
        if (i + 1 < argc && argv[i + 1][0] >= '1' && argv[i + 1][0] <= '5' && argv[i + 1][1] == '\0')
        {
            mon_log_set_level((MonLogLevel)(argv[i + 1][0] - '0'));
            mon_log_enable(1);
        }
    }
    if (core_up && s_runner == NULL)
    {
        SDL_Log("the ND-100 machine did not start: %s", why);
    }
    sx_runner_set_procs(s_runner, s_procs);
    /* TADADM (tad/tad.h): START-TADADM at the @ prompt starts it; its TAD sessions get rows. */
    if (s_runner != NULL)
    {
        SxTad *tad = sx_tad_create(s_runner);
        if (tad == NULL)
        {
            SDL_Log("TADADM: its host could not be made; START-TADADM will be refused");
        }
        sx_tad_set_tasks(tad, s_tasks);
        sx_runner_set_tad(s_runner, tad);
    }
#ifdef SX_HAVE_XLINK
    /* The XMSG link to another system (net/xlink.h): the key "link" of SINTRANX/settings/XMSG.json. */
    SxXlink *xlink = NULL;
    if (core_up)
    {
        SxXlinkSetting xs;
        char xwhy[600] = "";
        if (sx_xlink_setting_read(root, &xs, xwhy, sizeof xwhy) != 0)
        {
            SDL_Log("XMSG link: %s; no link", xwhy);
            (void)snprintf(s_link_lines, sizeof s_link_lines, "Link: none, the setting is wrong: %s",
                           xwhy);
        }
        else if (xs.mode != SX_XLINK_NONE)
        {
            /* Input on the link wakes TADADM's thread: the FD's XFSND (XFWTF) returns when the
             * acknowledgement arrives (BUGS.md S63). */
            xs.on_input = xlink_input_wakes_tad;
            xs.on_input_ctx = sx_runner_tad(s_runner);
            xlink = sx_xlink_start(kernel, &xs, xwhy, sizeof xwhy);
            (void)snprintf(s_link_lines, sizeof s_link_lines,
                           "Link: %s %s port %u, logical unit %oB\nPartner: system %s, number %u",
                           (xs.mode == SX_XLINK_LISTEN) ? "listens on" : "connects to", xs.address,
                           (unsigned)xs.port, (unsigned)xs.logical_unit, xs.remote_name,
                           (unsigned)xs.remote_number);
            if (xlink == NULL)
            {
                SDL_Log("XMSG link not started: %s", xwhy);
                const size_t at = strlen(s_link_lines);
                (void)snprintf(s_link_lines + at, sizeof s_link_lines - at,
                               "\nState: not started: %s", xwhy);
            }
            else
            {
                SDL_Log("XMSG link: %s %s port %u, system %s (%u)",
                        (xs.mode == SX_XLINK_LISTEN) ? "listening on" : "connecting to", xs.address,
                        (unsigned)xs.port, xs.remote_name, (unsigned)xs.remote_number);
            }
            SDL_SetAtomicPointer(&s_xlink_live, xlink);
        }
    }
#endif
    keyboard_language_read(core_up ? kernel : NULL);
    bool login_ok = true; /* a refused --user ends sintranx */
    static SxWm wm;
    sx_wm_init(&wm, desk_w, desk_h);
    char mcp_why[256] = "";
    s_ui_lock = SDL_CreateMutex();
    s_ui_done = SDL_CreateCondition();
    s_check_lock = SDL_CreateMutex();
    s_end_lock = SDL_CreateMutex();
    s_end_cond = SDL_CreateCondition();
    s_ui_event = SDL_RegisterEvents(1);
    if (s_ui_event != 0)
    {
        sx_win_set_wake(s_win, wake_loop_for_win, NULL); /* a drawing batch wakes the loop */
    }
    s_mcp = (s_ui_lock != NULL && s_ui_done != NULL && s_ui_event != 0 && s_end_lock != NULL &&
             s_end_cond != NULL)
                ? sx_mcp_start_at(mcp_address, mcp_port, s_tasks, mcp_why, sizeof mcp_why)
                : NULL;
    const SxMcpHost host = {.open_terminal = host_open_terminal,
                            .close_terminal = host_close_terminal,
                            .quit = host_quit,
                            .session_list = host_session_list,
                            .lock = host_lock,
                            .logout = host_logout,
                            .login = host_login,
                            .shutdown = host_shutdown,
                            .service = host_service,
                            .vm = host_vm,
                            .screenshot = host_screenshot,
                            .menu_open = host_menu_open,
                            .window_list = host_window_list,
                            .window_place = host_window_place,
                            .window_act = host_window_act,
                            .terminal_emulation = host_terminal_emulation,
                            .console_login = host_console_login,
                            .inspect = host_inspect,
                            .network = host_network,
                            .disc = host_disc};
    s_ren = ren;
    sx_mcp_set_host(s_mcp, &host);
    if (s_mcp == NULL)
    {
        SDL_Log("MCP server not started: %s", mcp_why);
    }
    char mcp_where[96];
    (void)snprintf(mcp_where, sizeof mcp_where, "%.40s:%u, MCP over HTTP /mcp", mcp_address,
                   (unsigned)sx_mcp_port(s_mcp));
    const int mcp_task =
        (s_mcp != NULL) ? sx_tasks_add(s_tasks, SX_TASK_SYSTEM, "MCP server", "", mcp_where, 0) : -1;
    if (!subsystems_up())
    {
        SDL_Log("native programs cannot be started");
    }
    const SxSshHost ssh_host = {.runner = s_runner, .tasks = s_tasks, .logins = s_logins};
    if (s_runner != NULL)
    {
        /* The batch processes' hidden sessions first: an initial APPEND-BATCH (the start-up
         * job, as on lane 2) is run by them (batch.h). */
        if (sx_batch_start(s_runner) != 0)
        {
            SDL_Log("batch processes: not started; batch jobs are not run");
        }
        /* SINTRAN's initial commands, as SYSTEM, before anyone logs in (initial_commands.h);
         * a line not carried out is named in the log. */
        (void)sx_initial_commands_run(s_runner, s_console1, NULL, NULL);
    }
    s_services = sx_services_create(s_tasks);
    if (s_services == NULL)
    {
        SDL_Log("services: out of memory");
    }
    s_svc_files = sx_service_files_open(s_runner);
    if (s_svc_files == NULL)
    {
        SDL_Log("services: no SYSTEM session for the service records; changes cannot be saved");
    }
    else
    {
        const SxServiceStore store = {sx_service_files_store, s_svc_files};
        sx_services_set_store(s_services, &store);
    }
    s_svc_host = (SxSvcHost){.services = s_services, .stop = tool_stop, .ctx = NULL};
    (void)sx_ssh_service_add(s_services, s_svc_files, argc, argv, &ssh_host); /* -1: said why */
#ifdef SX_HAVE_FA
    /* The COSMOS file server (cosmos/fa.h): off until SYSTEM starts it or its record says BOOT. */
    if (core_up)
    {
        (void)sx_fa_service_add(s_services, s_svc_files, kernel); /* -1: said why */
    }
#endif
    services_from_line(argc, argv);
    (void)sx_services_boot(s_services); /* those that do not start say why */
    machine_lines_add();
    sx_win_set_screen(s_win, desk_w, desk_h);
    clipboard_up();
    menu_up(&wm);
    int next_number = 1;
    page_show(&wm);
    if (s_runner == NULL)
    {
        sx_page_set_error(&s_page, "The SINTRAN core did not start: see the log.");
    }
    if (login_user != NULL)
    {
        login_ok = desktop_start(&wm, &next_number, login_user, login_password);
    }
    if (s_mcp != NULL)
    {
        /* After --user is logged in: a test that reads this line finds its terminal. */
        SDL_Log("MCP server on port %u", (unsigned)sx_mcp_port(s_mcp));
    }
    if (s_login != 0 && open_row != NULL)
    {
        size_t row = 0;
        while (row < MENU_COUNT && SDL_strcasecmp(MENU[row].label, open_row) != 0)
        {
            row++;
        }
        if (row < MENU_COUNT && MENU[row].admin_only &&
            SDL_strcasecmp(login_user_name(), SX_SERVICES_ADMIN) != 0)
        {
            /* The same rule as the start menu (menu_up): a row for SYSTEM only is not run for
             * anyone else, also when it is asked for by name at start. */
            char text[160];
            (void)snprintf(text, sizeof text, "--open %s: only %s may open %s; %s is logged in.",
                           MENU[row].label, SX_SERVICES_ADMIN, MENU[row].label, login_user_name());
            notice_show(text);
        }
        else if (row < MENU_COUNT && MENU[row].open != NULL)
        {
            MENU[row].open(&wm, &next_number);
        }
        else
        {
            SDL_Log("--open %s: no such start menu row", open_row);
        }
    }
    SDL_StartTextInput(win);

    bool running = login_ok;
    while (running)
    {
        SDL_Event ev;
        if (SDL_WaitEventTimeout(&ev, 100))
        {
            do
            {
                handle_event(&ev, &wm, &next_number);
            } while (SDL_PollEvent(&ev));
        }
        sx_win_woken(s_win); /* a 175B change from here on wakes the loop again */
        ui_run_queue(&wm, &next_number);
        close_exited(&wm);
        keyboards_sync(&wm);
        sx_programs_reap(s_subsystems, false);
        files_close_stopped(&wm);
        win_sync(&wm);
        check_tick(&wm, &next_number);
        logout_tick(&wm);
        service_tick();
        logout_lock(&wm);
        logout_reap();
        shutdown_tick(&wm);
        if (s_quit || s_signal != 0 || s_shutdown.phase == SHUTDOWN_DONE)
        {
            running = false;
        }
        draw(ren, &wm, (SDL_GetTicks() / 500) % 2 == 0);
        if (s_shutdown.phase == SHUTDOWN_FORCED)
        {
            /* Threads run on that never end, and nothing may be freed under them. */
            _Exit(1);
        }
        if (exit_after_ms != 0 && SDL_GetTicks() >= exit_after_ms)
        {
            running = false;
        }
    }

    SDL_Thread *watch = NULL;
    s_teardown_done = SDL_CreateSemaphore(0);
    if (s_teardown_done != NULL)
    {
        watch = SDL_CreateThread(teardown_watch, "teardown watch",
                                 (void *)(intptr_t)SHUTDOWN_LIMIT_MS);
    }
    {
        char stop_why[256];
        if (sx_services_stop_begin(s_services, SX_SSH_SERVICE, SX_SERVICES_ADMIN, stop_why,
                                   sizeof stop_why) == 0)
        {
            sx_services_stop_run(s_services, SX_SSH_SERVICE, NULL); /* as a dropped line */
        }
    }
    ui_close_queue();
    if (s_admin.thread != NULL)
    {
        SDL_WaitThread(s_admin.thread, NULL);
    }
    if (s_check.thread != NULL)
    {
        SDL_WaitThread(s_check.thread, NULL); /* ui_close_queue ended its waiting */
    }
    sx_password_wipe(s_check.old, sizeof s_check.old);
    page_wipe();
    sx_programs_reap(s_subsystems, true);
    win_sync(&wm);
    while (wm.count > 0)
    {
        close_window(&wm, wm.windows[wm.count - 1].id);
    }
    sx_reaper_destroy(s_reaper); /* waits for every terminal */
    s_reaper = NULL;
    sx_services_destroy(s_services); /* the reaper has run every stop */
    s_services = NULL;
    sx_service_files_close(s_svc_files);
    s_svc_files = NULL;
    sx_mcp_stop(s_mcp);
    SDL_DestroyMutex(s_check_lock);
    SDL_DestroyCondition(s_ui_done);
    SDL_DestroyMutex(s_ui_lock);
    SDL_DestroyCondition(s_end_cond); /* after sx_reaper_destroy: no terminal is ending */
    SDL_DestroyMutex(s_end_lock);
    s_mcp = NULL;
    (void)sx_tasks_remove(s_tasks, mcp_task);
#ifdef SX_HAVE_XLINK
    SDL_SetAtomicPointer(&s_xlink_live, NULL);
    sx_xlink_stop(xlink);
#endif
    subsystems_down();
    sx_procs_destroy(s_procs);
    s_procs = NULL;
    sx_win_destroy(s_win);
    s_win = NULL;
    machine_lines_remove();
    if (core_up)
    {
        (void)sx_core_stop(kernel);
    }
    (void)sx_tasks_remove(s_tasks, core_task);
    sx_kernel_stop(kernel);
    (void)sx_tasks_remove(s_tasks, kernel_task);
    (void)sx_tasks_remove(s_tasks, ui_task);
    sx_inspect_set_tasks(NULL);
    sx_tasks_destroy(s_tasks);
    sx_logins_destroy(s_logins);
    if (watch != NULL)
    {
        SDL_SignalSemaphore(s_teardown_done); /* every thread has ended: the watch ends too */
        SDL_WaitThread(watch, NULL);
    }
    SDL_DestroySemaphore(s_teardown_done);
    s_teardown_done = NULL;
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return login_ok ? 0 : 1;
}
