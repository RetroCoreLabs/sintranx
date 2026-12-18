/*
 * mcp.h - the MCP server inside sintranx: scripts, tests and MCP clients drive the program from
 * outside (src/docs/plan-scripting.md).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * One TCP listener on 127.0.0.1 (port SX_MCP_PORT), speaking MCP over HTTP: a POST to /mcp
 * carries one JSON-RPC message and the answer comes back as one JSON body. Many clients can be
 * connected at once; each connection has its own thread, and the tool calls run one at a time
 * (a wait for the screen lets the others in while it waits). The terminals are the program's
 * own windows: the server sees the same screens the person at the desktop sees.
 */
#ifndef SX_MCP_H
#define SX_MCP_H

#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "run.h"
#include "tasks.h"

/* The port: fixed, chosen by the owner 2026-12-02. If it is taken the server does not start. */
#define SX_MCP_PORT 5800

typedef struct SxMcp SxMcp;

/* What the server asks of the program for the tools that change the desktop. Each call is made
 * on a connection's thread and returns when the program has done it (on its UI thread). */
typedef struct
{
    int (*open_terminal)(void *ctx);             /* returns the new number, or -1 */
    int (*close_terminal)(void *ctx, int number); /* 0, or -1 when there is no such terminal */
    int (*quit)(void *ctx);                       /* 0: the program ends */
    void *ctx;
    /* The log-in sessions (src/docs/plan-sessions.md). Each writes its answer, or why it was
     * refused, into out, and returns 0 or -1. */
    int (*session_list)(void *ctx, char *out, size_t outn);
    int (*lock)(void *ctx, char *out, size_t outn);
    int (*logout)(void *ctx, const char *answer, char *out, size_t outn);
    int (*login)(void *ctx, const char *user, const char *password, char *out, size_t outn);
    int (*shutdown)(void *ctx, const char *answer, const char *user, const char *password,
                    char *out, size_t outn);
    /* The services (services/services.h): action "list", "start" or "stop"; name the
     * service; answer, for a stop with users connected, "stop" or "cancel" ("" none). */
    int (*service)(void *ctx, const char *action, const char *name, const char *answer, char *out,
                   size_t outn);
    /* The VM manager (vm/vm_manager.h): action "list", "show", "create", "edit", "delete",
     * "start" or "stop"; name the machine; text a whole definition file (create, edit). The
     * program calls sx_vm_act as the desktop's user, the call the VM manager window makes. */
    int (*vm)(void *ctx, const char *action, const char *name, const char *text, char *out,
              size_t outn);
    /* Pictures of the desktop for the user guide (src/docs/plan-user-guide.md). screenshot
     * draws the desktop as the person at it sees it (without the mouse pointer) and writes it,
     * or the window whose title is title ("" the whole desktop), to a PNG file at path; out
     * gets "WIDTHxHEIGHT path". menu_open runs a start menu row by its label with the start
     * menu's rules. window_list writes the shown windows, "id title" a line, front last. */
    int (*screenshot)(void *ctx, const char *path, const char *title, char *out, size_t outn);
    int (*menu_open)(void *ctx, const char *row, char *out, size_t outn);
    int (*window_list)(void *ctx, char *out, size_t outn);
    /* window_place moves the window whose title is title and sizes its frame (sx_wm_place);
     * out gets the frame it got, "x y w h", or why it was refused. */
    int (*window_place)(void *ctx, const char *title, int x, int y, int w, int h, char *out,
                        size_t outn);
    /* window_act: the tools that use the desktop's windows as a person does (mouse and keys
     * made into the events they give). action "list", "raise", "close", "type", "click" or
     * "read"; window an id in digits or a title ("page": the log-in or change-password page;
     * "" for type: the window with the keyboard); text what type types; keys key names typed
     * after it; nums x, y (content pixels), clicks (1, 2) and button (1 left, 3 right) of a
     * click. out gets the answer, or why it was refused. */
    int (*window_act)(void *ctx, const char *action, const char *window, const char *text,
                      const char *const *keys, size_t key_count, const int nums[4], char *out,
                      size_t outn);
    /* terminal_emulation: switch terminal number to emulation ("TDV 2200" or "VT100", as
     * its Terminal menu does), or with "" only tell which it has; out gets
     * "TERM <n>: <emulation>, terminal type <type>", or why it was refused. */
    int (*terminal_emulation)(void *ctx, int number, const char *emulation, char *out,
                              size_t outn);
    /* console_login: "Log in on console" in the console window's Terminal menu, for terminal
     * window number; out gets what happened, or why it was refused. */
    int (*console_login)(void *ctx, int number, char *out, size_t outn);
    /* inspect: the Inspector's records as text (apps/inspector.h sx_inspect_text); group NULL or
     * "" every group. 0, or -1 with out saying why. */
    int (*inspect)(void *ctx, const char *group, char *out, size_t outn);
    /* network: the Network window's text (apps/network_tool.h). 0, or -1 with out saying why. */
    int (*network)(void *ctx, char *out, size_t outn);
    /* disc: the disc drives (host/sx_discs.h) on the kernel thread. action "mount" (device, unit,
     * image), "unmount" (device, unit), "list". 0 and out what happened, or -1 with out saying why. */
    int (*disc)(void *ctx, const char *action, const char *device, int unit, const char *image, char *out,
                size_t outn);
} SxMcpHost;

/**
 * @brief Give the server the program's desktop calls (terminal_open, terminal_close, quit).
 *        Without them those tools answer that they are not available.
 * @param m    The server; NULL does nothing.
 * @param host Copied; NULL takes them away.
 */
void sx_mcp_set_host(SxMcp *m, const SxMcpHost *host);

/**
 * @brief Start the server.
 * @param port  The TCP port on 127.0.0.1 (SX_MCP_PORT; 0: any free port, for tests).
 * @param tasks The task list `tasks_list` shows; NULL: the tool answers with an empty list.
 * @param why   Receives the reason when the server does not start.
 * @param whyn  Size of why.
 * @return The server, or NULL (the port is taken, or out of memory; why says which).
 */
SxMcp *sx_mcp_start(uint16_t port, SxTasks *tasks, char *why, size_t whyn);

/**
 * @brief Start the server on a given IPv4 address (sx_mcp_start is this with "127.0.0.1").
 *        Another address than 127.0.0.1 lets other machines reach the server, which has no
 *        password: meant for a closed virtual machine whose host forwards one port to it
 *        (--mcp-address 0.0.0.0 in the boot image), never for a desktop on a network.
 * @param address The address in dotted form ("127.0.0.1", "0.0.0.0"); anything else is
 *                refused by name in why.
 * @param port    As for sx_mcp_start.
 * @param tasks   As for sx_mcp_start.
 * @param why     Receives the reason when the server does not start.
 * @param whyn    Size of why.
 * @return The server, or NULL.
 */
SxMcp *sx_mcp_start_at(const char *address, uint16_t port, SxTasks *tasks, char *why,
                       size_t whyn);

/**
 * @brief The port the server listens on (the one asked for, or the one the system chose when
 *        0 was asked for - the tests do that).
 * @param m The server.
 * @return The port; 0 when m is NULL.
 */
uint16_t sx_mcp_port(const SxMcp *m);

/**
 * @brief Stop the server: no new connections; open ones are closed. Every terminal must be
 *        removed first.
 * @param m The server; NULL does nothing.
 */
void sx_mcp_stop(SxMcp *m);

/**
 * @brief Make a terminal visible to the tools.
 * @param m      The server.
 * @param number The terminal's number (TERM <number>): its id in the tools.
 * @param con    Its console; stays valid until sx_mcp_remove_terminal returns.
 * @param session Its SINTRAN session, for the `run` tool; NULL: `run` is not available there.
 * @return 0; -1 when an argument is bad, the number is in use or the list is full.
 */
int sx_mcp_add_terminal(SxMcp *m, int number, SxConsole *con, SxSession *session);

/**
 * @brief The terminal is going away: the tools do not find it any more. Does not wait;
 *        sx_mcp_remove_terminal follows.
 * @param m      The server; NULL does nothing.
 * @param number The terminal's number.
 */
void sx_mcp_hide_terminal(SxMcp *m, int number);

/**
 * @brief Give a terminal its SINTRAN session for the run tool later, or take it away (NULL): the
 *        console window gets one at each log-in on terminal 1 and loses it at the log-out. Taking
 *        it away waits until no tool call uses the terminal, so the session may be freed after.
 * @param m       The server; NULL does nothing.
 * @param number  The terminal's number.
 * @param session The session, or NULL.
 */
void sx_mcp_set_session(SxMcp *m, int number, SxSession *session);

/**
 * @brief Take a terminal away from the tools. Returns when no tool call uses its console any
 *        more, so close the console first (a wait on its screen then ends at once).
 * @param m      The server; NULL does nothing.
 * @param number The terminal's number.
 */
void sx_mcp_remove_terminal(SxMcp *m, int number);

#endif
