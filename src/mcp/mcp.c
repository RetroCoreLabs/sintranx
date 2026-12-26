/*
 * mcp.c - the MCP server inside sintranx (see mcp.h).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 * Copyright (C) 2026 RetroCore Labs
 *
 * This program is free software; you can redistribute it and/or modify it under the terms of
 * the GNU General Public License version 2 as published by the Free Software Foundation.
 * See the LICENSE file in the repository root.
 *
 * Transport: MCP "Streamable HTTP" in its plain form - each POST /mcp carries one JSON-RPC
 * request and gets one application/json answer; a notification (no id) gets 202 and no body.
 * No server-to-client stream is offered (GET /mcp answers 405, which the specification allows).
 * Sockets are POSIX; the Windows build needs its own small part here (not built yet).
 */
#include "mcp.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <SDL3/SDL.h>

#include "sx_net.h"
#include "sysinfo.h"

#include "cJSON.h"
#include "command_lookup.h"
#include "mcp_steps.h"
#include "retroterm/rt_keys.h"
#include "sx_help.h"

#define MAX_TERMINALS 64
#define MAX_REQUEST (1024 * 1024) /* largest request body taken */
#define WAIT_DEFAULT_MS 30000u
#define SETTLE_DEFAULT_MS 500u /* terminal_settle: the quiet time when none is given */

/* MCP clients that may have a place in one terminal's output at a time (terminal_read_new) */
#define MAX_READERS 16

/* Where one MCP client has read a terminal's output to (terminal_read_new). */
typedef struct
{
    uint64_t client; /* its Mcp-Session-Id; 0: the slot is free */
    uint64_t next;   /* the byte count (sx_console_output_since) it reads from next */
} ReadPlace;

typedef struct
{
    int number;      /* 0: the slot is free */
    SxConsole *con;
    SxSession *session; /* NULL: no `run` */
    int refs;        /* tool calls using con now */
    bool leaving;    /* sx_mcp_remove_terminal is waiting for refs to reach 0 */
    ReadPlace reads[MAX_READERS]; /* guarded by SxMcp.lock; cleared with the slot */
} Terminal;

struct SxMcp
{
    SxSock listen_fd;
    SDL_Thread *accept_thread;
    volatile int stopping;
    SxTasks *tasks;

    SDL_Mutex *lock; /* the terminal list and the open connections */
    SDL_Condition *released; /* a terminal's refs went down */
    Terminal terms[MAX_TERMINALS];
    SxSock conn_fds[64];
    int conn_count;
    int threads_running;
    SDL_Condition *thread_ended;

    SDL_Mutex *call_lock; /* tool calls run one at a time */
    SxMcpHost host;       /* guarded by lock */
    uint64_t last_client; /* the Mcp-Session-Id last given out by initialize; guarded by lock */
};

typedef struct
{
    SxMcp *m;
    SxSock fd;
} Conn;

/* ---- the terminal list ---- */

static SxConsole *term_take(SxMcp *m, int number, SxSession **session)
{
    SxConsole *con = NULL;
    SDL_LockMutex(m->lock);
    for (int i = 0; i < MAX_TERMINALS; i++)
    {
        if (m->terms[i].number == number && number != 0 && !m->terms[i].leaving)
        {
            m->terms[i].refs++;
            con = m->terms[i].con;
            if (session != NULL)
            {
                *session = m->terms[i].session;
            }
            break;
        }
    }
    SDL_UnlockMutex(m->lock);
    return con;
}

static void term_give_back(SxMcp *m, int number)
{
    SDL_LockMutex(m->lock);
    for (int i = 0; i < MAX_TERMINALS; i++)
    {
        if (m->terms[i].number == number)
        {
            m->terms[i].refs--;
            SDL_BroadcastCondition(m->released);
            break;
        }
    }
    SDL_UnlockMutex(m->lock);
}

int sx_mcp_add_terminal(SxMcp *m, int number, SxConsole *con, SxSession *session)
{
    if (m == NULL || con == NULL || number <= 0)
    {
        return -1;
    }
    int rc = -1;
    SDL_LockMutex(m->lock);
    int free_slot = -1;
    bool used = false;
    for (int i = 0; i < MAX_TERMINALS; i++)
    {
        if (m->terms[i].number == number)
        {
            used = true;
        }
        if (m->terms[i].number == 0 && free_slot < 0)
        {
            free_slot = i;
        }
    }
    if (!used && free_slot >= 0)
    {
        m->terms[free_slot].number = number;
        m->terms[free_slot].con = con;
        m->terms[free_slot].session = session;
        m->terms[free_slot].refs = 0;
        m->terms[free_slot].leaving = false;
        rc = 0;
    }
    SDL_UnlockMutex(m->lock);
    return rc;
}

void sx_mcp_hide_terminal(SxMcp *m, int number)
{
    if (m == NULL)
    {
        return;
    }
    SDL_LockMutex(m->lock);
    for (int i = 0; i < MAX_TERMINALS; i++)
    {
        if (m->terms[i].number == number)
        {
            m->terms[i].leaving = true;
        }
    }
    SDL_UnlockMutex(m->lock);
}

void sx_mcp_remove_terminal(SxMcp *m, int number)
{
    if (m == NULL)
    {
        return;
    }
    SDL_LockMutex(m->lock);
    for (int i = 0; i < MAX_TERMINALS; i++)
    {
        if (m->terms[i].number == number)
        {
            m->terms[i].leaving = true;
            while (m->terms[i].refs > 0)
            {
                SDL_WaitCondition(m->released, m->lock);
            }
            memset(&m->terms[i], 0, sizeof m->terms[i]);
            break;
        }
    }
    SDL_UnlockMutex(m->lock);
}

void sx_mcp_set_session(SxMcp *m, int number, SxSession *session)
{
    if (m == NULL)
    {
        return;
    }
    SDL_LockMutex(m->lock);
    for (int i = 0; i < MAX_TERMINALS; i++)
    {
        if (m->terms[i].number == number)
        {
            /* Taken away: no tool call may still hold the old one when this returns. */
            while (session == NULL && m->terms[i].refs > 0)
            {
                SDL_WaitCondition(m->released, m->lock);
            }
            m->terms[i].session = session;
            break;
        }
    }
    SDL_UnlockMutex(m->lock);
}

/* ---- the screen as text ---- */

#define SCREEN_BYTES SX_CONSOLE_TEXT_MAX

/* The rows of the terminal's screen (25 on a TDV 2200, 24 on a VT100) as UTF-8, trailing
 * blanks cut, each ended by LF (sx_console_read_text). out must hold SCREEN_BYTES bytes.
 * Returns the change count of the copy. */
static uint64_t screen_text(SxConsole *con, char *out, int *col, int *row)
{
    return sx_console_read_text(con, out, SCREEN_BYTES, col, row);
}

/* ---- the tools ---- */

typedef struct
{
    const char *name;
    const char *description;
    const char *schema; /* JSON of the input schema */
} ToolInfo;

static const ToolInfo TOOLS[] = {
    {"terminal_list", "List the terminal windows: their numbers (the id the other tools take).",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"terminal_readscreen",
     "The lines of a terminal's screen (25 on a TDV 2200, 24 on a VT100) and the cursor.",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"}},"
     "\"required\":[\"terminal\"]}"},
    {"terminal_keywait",
     "Whether a program on the terminal waits for a key now: \"waiting\" or \"not waiting\". "
     "For typing the next line when the program reads, not on a timer.",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"}},"
     "\"required\":[\"terminal\"]}"},
    {"terminal_output",
     "The bytes written to a terminal since a byte count, exactly as written (screen control "
     "and parity bit included): the new count, a line end, then the bytes in hex. from: the "
     "count an earlier call returned, 0 for all still kept (the last 65536).",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"},"
     "\"from\":{\"type\":\"integer\"}},\"required\":[\"terminal\"]}"},
    {"terminal_read_new",
     "All text written to a terminal since this client's previous terminal_read_new (the first "
     "call: everything still kept), also the lines that rolled off the screen. Each MCP client "
     "(Mcp-Session-Id from initialize) has its own place. The parity bit is removed, CR is left "
     "out, other control bytes come as \\ and three octal digits. When more was written than "
     "the terminal keeps (the last 65536 bytes), the first line says how many bytes were dropped.",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"}},"
     "\"required\":[\"terminal\"]}"},
    {"terminal_send",
     "Type into a terminal: the text as keys (use \\r for RETURN), then the named keys "
     "(UP, DOWN, LEFT, RIGHT, HOME, END, DELETE, RETURN, ESCAPE, BACKSPACE, TAB, NUL, or any key "
     "of the TDV 2200 by its Norwegian or English name: MERK, FELT, SLUTT, HELP, P1 ...; "
     "at the @ prompt a key of several bytes does nothing). paste: text pasted first, as "
     "Ctrl+Shift+V or Shift+Insert paste the clipboard (the user's language: Norwegian AE OE AA "
     "as [ \\\\ ], every line end as RETURN, a long text fed as the program reads). "
     "bytes: numbers 0 to 255, each typed as one key, after the text and before the keys; the only "
     "way to type a byte 0 in a sequence (a \\\\u0000 in text or paste is refused, as the text "
     "would end there).",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"},"
     "\"paste\":{\"type\":\"string\"},"
     "\"text\":{\"type\":\"string\"},"
     "\"bytes\":{\"type\":\"array\",\"items\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":255}}"
     ","
     "\"keys\":{\"type\":\"array\",\"items\":{\"type\":"
     "\"string\"}}},\"required\":[\"terminal\"]}"},
    {"terminal_settle",
     "Wait until a terminal's screen has had no change for quiet_ms milliseconds (default 500), "
     "or the time runs out. Returns settled and the screen. For pictures of a program: take "
     "them when it has finished drawing.",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"},"
     "\"quiet_ms\":{\"type\":\"integer\"},\"timeout_ms\":{\"type\":\"integer\"}},"
     "\"required\":[\"terminal\"]}"},
    {"terminal_waitfor",
     "Wait until text is on a terminal's screen (or the time runs out). Returns whether it "
     "was found and the screen.",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"},"
     "\"text\":{\"type\":\"string\"},\"timeout_ms\":{\"type\":\"integer\"}},"
     "\"required\":[\"terminal\",\"text\"]}"},
    {"tasks_list", "The task manager's list: what runs in sintranx.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"system_info",
     "What this sintranx is and how things stand: the About window's text "
     "(version, commit, build, submodule commits, program MD5, host, SINTRAN now).",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"terminal_open", "Open a new terminal window; returns its number.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"terminal_close", "Close a terminal window (a program running in it is stopped).",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"}},"
     "\"required\":[\"terminal\"]}"},
    {"terminal_emulation",
     "Switch a terminal window to another terminal emulation, as its Terminal menu (the T box "
     "in its title bar) and Ctrl+Shift+T do: \"TDV 2200\" (the default, SINTRAN terminal type "
     "103) or \"VT100\" (type 6). The screen starts blank. Without emulation it only tells "
     "which one the window has.",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"},"
     "\"emulation\":{\"type\":\"string\",\"enum\":[\"TDV 2200\",\"VT100\"]}},"
     "\"required\":[\"terminal\"]}"},
    {"inspect",
     "The Inspector's records (start menu row Inspector): ndmonlib's sessions, programs, "
     "terminals, TADs, open files, reservations and XMSG ports, one group a heading and a row a "
     "record, read only. group names one (case not counted); without it every group.",
     "{\"type\":\"object\",\"properties\":{\"group\":{\"type\":\"string\"}}}"},
    {"network",
     "The Network window's text (start menu row Network): the XMSG system number and name, the "
     "link of SINTRANX/settings/XMSG.json and its state, the remote systems and routes XROUT "
     "knows. Read only.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"console_login",
     "Choose \"Log in on console\" in the console window's Terminal menu: the window (the start "
     "menu row Console, a scrolling log of terminal 1 until then) becomes SINTRAN's terminal 1, "
     "silent until ESCAPE, then the log-in: ENTER, the user name, the password.",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"}},"
     "\"required\":[\"terminal\"]}"},
    {"run",
     "Type a command line at a terminal's @ prompt and wait until the shell has finished it. "
     "Returns how it ended (a command, a program that ended, or a program stopped and why) "
     "and the screen.",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"},"
     "\"line\":{\"type\":\"string\"},\"timeout_ms\":{\"type\":\"integer\"}},"
     "\"required\":[\"terminal\",\"line\"]}"},
    {"mon_log",
     "The monitor-call log of a terminal's programs (one file per run in <root>/MON-LOG: each "
     "call in order, the machine, every input and output, octal). on true: every program run "
     "from that terminal from now on writes one; on false: no more. read true: returns the "
     "last log file of the terminal (its path on the first line), the last max_bytes of it.",
     "{\"type\":\"object\",\"properties\":{\"terminal\":{\"type\":\"integer\"},"
     "\"on\":{\"type\":\"boolean\"},\"read\":{\"type\":\"boolean\"},"
     "\"max_bytes\":{\"type\":\"integer\"}},\"required\":[\"terminal\"]}"},
    {"session_list",
     "The log-in sessions, one a line: number, user, kind (desktop, telnet, ssh), state (active, "
     "locked, ending), and what is in it.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"lock", "Lock the desktop: the log-in page is shown, the session's programs run on.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"logout",
     "Log the desktop's user out, as the start menu does: the session's programs get CLOSE. "
     "Says \"logged out\", or \"asking\" and the programs left, which answer decides: anyway or "
     "cancel. It goes on by itself when they have ended (see session_list).",
     "{\"type\":\"object\",\"properties\":{\"answer\":{\"type\":\"string\",\"enum\":[\"anyway\","
     "\"cancel\"]}}}"},
    {"login",
     "Log in on the log-in page: a user's locked session is shown again, another user gets a new "
     "one.",
     "{\"type\":\"object\",\"properties\":{\"user\":{\"type\":\"string\"},"
     "\"password\":{\"type\":\"string\"}},\"required\":[\"user\"]}"},
    {"shutdown",
     "Shut sintranx down, as the start menu does: as the desktop's user, who must be in the group "
     "ADMIN, or on the log-in page as the user and password given. Programs get CLOSE. Says "
     "\"shutting down\", or \"asking\" and what is left, which answer decides: anyway or cancel.",
     "{\"type\":\"object\",\"properties\":{\"answer\":{\"type\":\"string\",\"enum\":[\"anyway\","
     "\"cancel\"]},\"user\":{\"type\":\"string\"},\"password\":{\"type\":\"string\"}}}"},
    {"service_list",
     "The services, one a line: name, state (stopped, running, stopping), start (boot, manual, "
     "disabled), where while it runs, after=NAMES when it depends on others, refused: why when "
     "its last start was refused.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"service_set_mode",
     "Set when a service starts and save it in its record SINTRANX/services/NAME.json: "
     "automatic (at boot), manual or disabled. The desktop's user must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},"
     "\"mode\":{\"type\":\"string\",\"enum\":[\"automatic\",\"manual\",\"disabled\"]}},"
     "\"required\":[\"name\",\"mode\"]}"},
    {"service_depends",
     "Set the services a service depends on (they are started first and must run), names with "
     "commas between, empty for none; saved in its record. A ring or an unknown name is refused. "
     "The desktop's user must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},"
     "\"after\":{\"type\":\"string\"}},\"required\":[\"name\",\"after\"]}"},
    {"service_show",
     "A service's record as the JSON of SINTRANX/services/NAME.json (name, program, start, "
     "after, parameters, comment), then a line with FAILED: why when its last start failed. "
     "The desktop's user must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},"
     "\"required\":[\"name\"]}"},
    {"service_set_settings",
     "Set a service's parameters, name=value with spaces between (the ssh server: "
     "port=2222 address=127.0.0.1); name= takes one away. Saved in its record; a running "
     "service uses them at its next start. The desktop's user must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},"
     "\"settings\":{\"type\":\"string\"}},\"required\":[\"name\",\"settings\"]}"},
    {"service_set_comment",
     "Set a service's comment (free text, empty for none), saved in its record. The desktop's "
     "user must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},"
     "\"comment\":{\"type\":\"string\"}},\"required\":[\"name\",\"comment\"]}"},
    {"service_start",
     "Start a stopped service (SSH), and first the services it depends on. The desktop's user "
     "must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},"
     "\"required\":[\"name\"]}"},
    {"service_stop",
     "Stop a running service (SSH). The desktop's user must be SYSTEM. With users connected it "
     "says \"asking\" and who, and shows the question on the desktop; answer stop or cancel "
     "decides. At a stop each user is told, their program is ended and they are logged out.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},"
     "\"answer\":{\"type\":\"string\",\"enum\":[\"stop\",\"cancel\"]}},"
     "\"required\":[\"name\"]}"},
    {"disc_list",
     "The disc drives with an image in them, one a line: device, unit, image file, the directory "
     "name "
     "on the disc, and whether it is entered (ENTER-DIRECTORY) with its directory index.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"disc_mount",
     "Put a disc image in a drive unit, as a floppy is put in the drive: FLOPPY-DISC-1 units 0 and "
     "1, "
     "or a hard disc DISC-SCSI-<n> with any unit. The image must be an NDFS image; it is read and "
     "written in place. Then ENTER-DIRECTORY ,<device>,<unit> makes its directory available to "
     "programs.",
     "{\"type\":\"object\",\"properties\":{\"device\":{\"type\":\"string\"},"
     "\"unit\":{\"type\":\"integer\"},\"image\":{\"type\":\"string\"}},"
     "\"required\":[\"device\",\"unit\",\"image\"]}"},
    {"disc_unmount",
     "Take the image out of a drive unit (the floppy taken out). Refused while its directory is "
     "entered: RELEASE-DIRECTORY first. With disc_mount, this changes a floppy while programs run.",
     "{\"type\":\"object\",\"properties\":{\"device\":{\"type\":\"string\"},"
     "\"unit\":{\"type\":\"integer\"}},\"required\":[\"device\",\"unit\"]}"},
    {"vm_list",
     "The virtual machines, one a line: name, kind, state, CPU number and memory when set. Every "
     "machine is off: the VM engine is not built yet. The desktop's user must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"vm_show",
     "A virtual machine's definition file SINTRANX/vms/NAME.json, as its JSON text. "
     "The desktop's user must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"]"
     "}"},
    {"vm_create",
     "Make a virtual machine from the whole text of a definition file: one JSON object with "
     "name, kind, cpu_number, memory_kw, disks [{unit, image}], boot, terminals [{line, type}], "
     "hdlc [{line, cable, ...}], ethernet [{switch}], start, stop, comment "
     "(src/docs/plan-virtual-machines.md). A bad file is refused with where in it and why. The "
     "desktop's user must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\"}},"
     "\"required\":[\"text\"]}"},
    {"vm_edit",
     "Replace a virtual machine's definition with the whole JSON text of a file; another name in "
     "the text renames it. The desktop's user must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},"
     "\"text\":{\"type\":\"string\"}},\"required\":[\"name\",\"text\"]}"},
    {"vm_delete",
     "Delete a virtual machine's definition file (its disk images stay). The "
     "desktop's user must be SYSTEM.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"]"
     "}"},
    {"vm_start", "Start a virtual machine. Refused today: the VM engine is not built yet.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"]"
     "}"},
    {"vm_stop", "Stop a virtual machine. Refused today: the VM engine is not built yet.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"]"
     "}"},
    {"screenshot",
     "Write the desktop as it is drawn (without the mouse pointer), or one window of it by its "
     "title, to a PNG file at path, on the machine sintranx runs on. Says WIDTHxHEIGHT and the "
     "path. Made for the user guide's pictures (src/docs/plan-user-guide.md).",
     "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},"
     "\"window\":{\"type\":\"string\"}},\"required\":[\"path\"]}"},
    {"menu_open",
     "Run a start menu row by its label (New terminal, File browser, Text editor, Window demo, "
     "Drawing demo, Task manager, Services, Users, Keyboard keys, Key list, ...), with the start "
     "menu's rules: the rows for SYSTEM only are refused for other users.",
     "{\"type\":\"object\",\"properties\":{\"row\":{\"type\":\"string\"}},"
     "\"required\":[\"row\"]}"},
    {"window_list", "The desktop's shown windows, one a line: id, then the title; front last.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"window_place",
     "Move a window, by its title, so its frame's top left corner is at x, y, and size the "
     "frame to w x h desktop pixels, title bar and border included. A window whose contents "
     "have a fixed size (a terminal's 80 x 25 grid) is scaled to fit inside, so its frame may "
     "come out smaller on one side. Says the frame it got: x y w h. Refused for a maximised "
     "window. Made for the scene pictures (src/tools/scenes/).",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"},"
     "\"x\":{\"type\":\"integer\"},\"y\":{\"type\":\"integer\"},\"w\":{\"type\":\"integer\"},"
     "\"h\":{\"type\":\"integer\"}},\"required\":[\"window\",\"x\",\"y\",\"w\",\"h\"]}"},
    {"windows",
     "The desktop's shown windows, one a line, front last: id, kind (terminal, tasks, files, "
     "program, keyboard), state (focus: it has the keyboard; back; minimized), title. While the "
     "log-in or change-password page covers the desktop it is the first line, id 0, kind page, "
     "with its heading; it then has the keyboard and the other tools act only on it.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"window_raise",
     "Bring a window (id or title) to the front, also from minimised; it gets "
     "the keyboard unless it never takes it. Says the id and whether it has the keyboard.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"}},"
     "\"required\":[\"window\"]}"},
    {"window_close",
     "Close a window (id or title) as its close box does: a program's window "
     "gets a CLOSE event and its program decides (it may ask first: answer \"asked\"), others "
     "close (\"closed\"). window \"page\" cancels the change-password page.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"}},"
     "\"required\":[\"window\"]}"},
    {"window_type",
     "Type into a window as the keyboard does: text first (characters), then keys, each a key "
     "name with modifiers (Return, Escape, Tab, Backspace, Delete, Up, Down, Left, Right, Home, "
     "End, PageUp, PageDown, F1, CTRL+S, SHIFT+Tab ...). window: id, title or \"page\"; it is "
     "brought to the front first. No window: the one that has the keyboard.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"},"
     "\"text\":{\"type\":\"string\"},\"keys\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}}}"
     "}"},
    {"window_click",
     "Click in a window as the mouse does: x, y in its content (window_read gives the places), "
     "the window brought to the front first; clicks 2 a double click; button 3 the right "
     "button. For window \"page\" x, y are desktop pixels.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"},"
     "\"x\":{\"type\":\"integer\"},\"y\":{\"type\":\"integer\"},\"clicks\":{\"type\":\"integer\"},"
     "\"button\":{\"type\":\"integer\"}},\"required\":[\"window\",\"x\",\"y\"]}"},
    {"window_drag",
     "Drag with the mouse as a person does: press the left button at x, y, move to to_x, to_y "
     "in small steps, release. Desktop pixels (window_list and windows give no frames; "
     "window_place says one). A drag on a border sizes a window, on the title bar moves it.",
     "{\"type\":\"object\",\"properties\":{\"x\":{\"type\":\"integer\"},"
     "\"y\":{\"type\":\"integer\"},\"to_x\":{\"type\":\"integer\"},\"to_y\":{\"type\":\"integer\"}}"
     ","
     "\"required\":[\"x\",\"y\",\"to_x\",\"to_y\"]}"},
    {"menu_show",
     "Open the start menu as a click on its button does (it stays open and drawn, for a "
     "screenshot) and list its rows, one a line: the click point x,y in desktop pixels, the "
     "label, and \"heading\" for a row that opens nothing. Only the rows the user may see.",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"window_scroll",
     "Turn the mouse wheel over x, y of a window's content: steps above 0 away from the user "
     "(towards the top of a list or text), below 0 towards the user.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"},"
     "\"x\":{\"type\":\"integer\"},\"y\":{\"type\":\"integer\"},\"steps\":{\"type\":\"integer\"}},"
     "\"required\":[\"window\",\"x\",\"y\",\"steps\"]}"},
    {"window_read",
     "What a window shows, as text. A terminal or the task manager: its 25 rows. The file "
     "browser: its lists with the click point of every row, the chosen one marked \"> \", and "
     "the details. A program's window (editor, services, users, ...): one line an element, "
     "`kind x,y,w,h \"text\"`, list rows and text lines under it. The page: fields (secret ones "
     "as stars), buttons with their click points, error. An on-screen keyboard: one line a key, "
     "`key x,y,w,h \"c\"`, c the character it types without SHIFT (\"\" for a word key).",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"}},"
     "\"required\":[\"window\"]}"},
    {"window_boxes",
     "The boxes in a window's title bar, one a line: close, maximize, minimize, keyboard (a "
     "terminal's on-screen keyboard), menu (a terminal's Terminal menu), each `name x,y,w,h` in "
     "desktop pixels; window_drag from and to the middle of one clicks it.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"}},"
     "\"required\":[\"window\"]}"},
    {"help_search",
     "Search the SINTRAN help: commands whose name is the query, whose name the query is a short "
     "form of (as the @ prompt takes it: LI-FI is LIST-FILES), whose name holds it, or whose "
     "description holds every word of it. One line a command: the name, then yes / not yet "
     "(sintranx carries it out or not), own (a sintranx command), service or ND-500. An "
     "empty query lists all.",
     "{\"type\":\"object\",\"properties\":{\"query\":{\"type\":\"string\"}}}"},
    {"help_show",
     "A command's page of the SINTRAN III Reference Manual ND-60.128.5, whole: the name, one "
     "line if sintranx does not carry it out yet, then the manual's text. The name may be a "
     "short form; an unknown or ambiguous "
     "name is an error that says so.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},"
     "\"required\":[\"name\"]}"},
    /* The step tools (mcp_steps.c): each does a person's clicks and typing on a window. */
    {"password_change",
     "Change the desktop user's password on the change-password page as a person does (the page "
     "is opened by the start menu row when it is not shown): old, new and again (again: new "
     "when not given) typed into its fields, then Change. Says \"changed\", or \"refused: \" "
     "and the page's error line. cancel true presses Cancel instead.",
     "{\"type\":\"object\",\"properties\":{\"old\":{\"type\":\"string\"},\"new\":{\"type\":"
     "\"string\"},\"again\":{\"type\":\"string\"},\"cancel\":{\"type\":\"boolean\"}}}"},
    {"files_select",
     "In the file browser (opened from the start menu when not shown): click the user's row "
     "(user, optional) and then the file's row (file as NAME:TYPE), scrolling the lists as "
     "needed. Says the Details panel.",
     "{\"type\":\"object\",\"properties\":{\"user\":{\"type\":\"string\"},\"file\":{\"type\":"
     "\"string\"}},\"required\":[\"file\"]}"},
    {"files_open",
     "As files_select, with a double click on the file: a program starts in a new terminal, a "
     "text opens in the editor. Says the title of the window that came.",
     "{\"type\":\"object\",\"properties\":{\"user\":{\"type\":\"string\"},\"file\":{\"type\":"
     "\"string\"}},\"required\":[\"file\"]}"},
    {"editor_open",
     "In the text editor (opened from the start menu when not shown): File, Open, the file "
     "(as (USER)NAME:TYPE or NAME:TYPE) typed into the dialog's name field, Open. With unsaved "
     "text the editor asks first: answer \"save\" or \"do not save\" (none: nothing is opened). "
     "Says the editor's status line, or why it was not opened.",
     "{\"type\":\"object\",\"properties\":{\"file\":{\"type\":\"string\"},\"answer\":{\"type\":"
     "\"string\"}},\"required\":[\"file\"]}"},
    {"editor_save",
     "In the text editor: File, Save. A text with no file yet gets the Save as dialog, and file "
     "is typed there. Says \"saved\" and the status line, or why not.",
     "{\"type\":\"object\",\"properties\":{\"file\":{\"type\":\"string\"}}}"},
    {"user_add",
     "In the Users tool (opened from the start menu; SYSTEM only): name and pages typed into "
     "its fields, then Create. Says the tool's note line (SINTRAN's answer).",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},\"pages\":{\"type\":"
     "\"string\"}},\"required\":[\"name\"]}"},
    {"user_remove",
     "In the Users tool: name typed, then Delete; the tool asks in a question box. answer "
     "\"delete\" or \"cancel\" presses that button; without answer it says \"asking: \" and the "
     "question, and the box stays for a later call with answer.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},\"answer\":{\"type\":"
     "\"string\",\"enum\":[\"delete\",\"cancel\"]}}}"},
    {"user_set",
     "In the Users tool: name and pages typed, then Give space (SINTRAN's GIVE-USER-SPACE). Says "
     "the note line.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},\"pages\":{\"type\":"
     "\"string\"}},\"required\":[\"name\",\"pages\"]}"},
    {"keys_set",
     "In the Keyboard keys tool (opened from the start menu when not shown): the key's row "
     "(key, as the list names it: Alt+B, F9, Shift+F1 ...) and what it sends (sends: Default, "
     "None, or a TDV key's code such as G53) chosen in the two lists, then Set key. Says the "
     "key's row afterwards and the note line.",
     "{\"type\":\"object\",\"properties\":{\"key\":{\"type\":\"string\"},\"sends\":{\"type\":"
     "\"string\"}},\"required\":[\"key\",\"sends\"]}"},
    {"clipboard_get", "The text on the desktop's clipboard (what a paste would give).",
     "{\"type\":\"object\",\"properties\":{}}"},
    {"clipboard_paste",
     "Paste into a window (id or title) as the keyboard does: Ctrl+Shift+V in a terminal, "
     "Ctrl+V in a program's window. text, when given, is put on the clipboard first, as a copy "
     "in another program does.",
     "{\"type\":\"object\",\"properties\":{\"window\":{\"type\":\"string\"},\"text\":{\"type\":"
     "\"string\"}},\"required\":[\"window\"]}"},
    {"quit", "End sintranx at once.", "{\"type\":\"object\",\"properties\":{}}"},
};

#define TOOL_COUNT (sizeof TOOLS / sizeof TOOLS[0])

static cJSON *text_result(const char *text, bool is_error)
{
    cJSON *res = cJSON_CreateObject();
    cJSON *content = cJSON_AddArrayToObject(res, "content");
    cJSON *item = cJSON_CreateObject();
    cJSON_AddStringToObject(item, "type", "text");
    cJSON_AddStringToObject(item, "text", text);
    cJSON_AddItemToArray(content, item);
    if (is_error)
    {
        cJSON_AddBoolToObject(res, "isError", true);
    }
    return res;
}

static int named_key(const char *name)
{
    static const struct
    {
        const char *name;
        int key;
    } KEYS[] = {
        {"UP", SX_KEY_UP},         {"DOWN", SX_KEY_DOWN},     {"LEFT", SX_KEY_LEFT},
        {"RIGHT", SX_KEY_RIGHT},   {"HOME", SX_KEY_HOME},     {"END", SX_KEY_END},
        {"DELETE", SX_KEY_DELETE}, {"RETURN", 015},           {"ESCAPE", 033},
        {"BACKSPACE", 010},        {"TAB", 011},
        /* NUL (CTRL-@): a JSON text cannot carry byte 0; COS-CONN-TO-E02's local character is 0 */
        {"NUL", 0},
    };
    for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++)
    {
        if (strcasecmp(name, KEYS[i].name) == 0)
        {
            return KEYS[i].key;
        }
    }
    return -1;
}

static cJSON *tool_terminal_list(SxMcp *m)
{
    char text[MAX_TERMINALS * 12 + 1] = "";
    size_t n = 0;
    SDL_LockMutex(m->lock);
    for (int i = 0; i < MAX_TERMINALS; i++)
    {
        if (m->terms[i].number != 0 && !m->terms[i].leaving)
        {
            const int w = snprintf(text + n, sizeof text - n, "%d\n", m->terms[i].number);
            if (w > 0 && (size_t)w < sizeof text - n)
            {
                n += (size_t)w;
            }
        }
    }
    SDL_UnlockMutex(m->lock);
    return text_result(text, false);
}

static cJSON *tool_readscreen(SxConsole *con)
{
    char text[SCREEN_BYTES + 64];
    int col = 0;
    int row = 0;
    (void)screen_text(con, text, &col, &row);
    const size_t n = strlen(text);
    (void)snprintf(text + n, sizeof text - n, "cursor row %d column %d\n", row, col);
    return text_result(text, false);
}

/* The bytes written to the terminal since the count "from": the new count, LF, the bytes in
 * hex (two capital digits a byte), so every byte comes back exactly as written. */
static cJSON *tool_output(SxConsole *con, const cJSON *args)
{
    const cJSON *f = cJSON_GetObjectItemCaseSensitive(args, "from");
    const uint64_t from = (cJSON_IsNumber(f) && f->valuedouble > 0) ? (uint64_t)f->valuedouble : 0;
    static char bytes[SX_CONSOLE_OUTPUT_KEEP];
    static char text[(2 * SX_CONSOLE_OUTPUT_KEEP) + 32];
    uint64_t total = 0;
    const size_t n = sx_console_output_since(con, from, bytes, sizeof bytes, &total);
    int at = snprintf(text, sizeof text, "%llu\n", (unsigned long long)total);
    static const char HEX[] = "0123456789ABCDEF";
    for (size_t i = 0; i < n; i++)
    {
        text[at] = HEX[((unsigned char)bytes[i]) >> 4];
        text[at + 1] = HEX[((unsigned char)bytes[i]) & 0x0Fu];
        at += 2;
    }
    text[at] = '\0';
    return text_result(text, false);
}

/* The place of a client in terminal "number"'s output, made at 0 when it has none; NULL when the
 * terminal is gone or MAX_READERS clients have a place already. Lock held. */
static ReadPlace *read_place(SxMcp *m, int number, uint64_t client)
{
    for (int i = 0; i < MAX_TERMINALS; i++)
    {
        if (m->terms[i].number != number || m->terms[i].leaving)
        {
            continue;
        }
        ReadPlace *free_place = NULL;
        for (int r = 0; r < MAX_READERS; r++)
        {
            ReadPlace *p = &m->terms[i].reads[r];
            if (p->client == client)
            {
                return p;
            }
            if (p->client == 0 && free_place == NULL)
            {
                free_place = p;
            }
        }
        if (free_place != NULL)
        {
            free_place->client = client;
            free_place->next = 0;
        }
        return free_place;
    }
    return NULL;
}

/* Output bytes as text: the parity bit off, CR left out, LF and TAB as they are, every other
 * control byte as \ and three octal digits. Returns the length put in out (NUL-ended). */
static size_t output_as_text(const char *bytes, size_t n, char *out, size_t cap)
{
    size_t at = 0;
    for (size_t i = 0; i < n && at + 5 < cap; i++)
    {
        const unsigned char b = (unsigned char)bytes[i] & 0x7Fu;
        if (b == '\r')
        {
            continue;
        }
        if (b == '\n' || b == '\t' || (b >= 040 && b < 0177))
        {
            out[at++] = (char)b;
        }
        else
        {
            at += (size_t)snprintf(out + at, cap - at, "\\%03o", b);
        }
    }
    out[at] = '\0';
    return at;
}

/* terminal_read_new: the text written to terminal "number" since this client's previous call.
 * Called with call_lock held. */
static cJSON *tool_read_new(SxMcp *m, SxConsole *con, int number, uint64_t client)
{
    if (client == 0)
    {
        return text_result("terminal_read_new needs the Mcp-Session-Id header the answer to "
                           "initialize gave: without it the server cannot tell whose place it is",
                           true);
    }
    SDL_LockMutex(m->lock);
    const bool known = client <= m->last_client;
    ReadPlace *place = known ? read_place(m, number, client) : NULL;
    const uint64_t from = (place != NULL) ? place->next : 0;
    SDL_UnlockMutex(m->lock);
    if (!known)
    {
        return text_result("this Mcp-Session-Id was not given out by this server", true);
    }
    if (place == NULL)
    {
        return text_result("too many clients read this terminal (16)", true);
    }
    static char bytes[SX_CONSOLE_OUTPUT_KEEP];
    static char text[(4 * SX_CONSOLE_OUTPUT_KEEP) + 128];
    uint64_t total = 0;
    const size_t n = sx_console_output_since(con, from, bytes, sizeof bytes, &total);
    /* sx_console_output_since starts at the oldest byte kept when from is older */
    const uint64_t dropped = (total - from) - (uint64_t)n;
    size_t at = 0;
    if (dropped > 0)
    {
        at =
            (size_t)snprintf(text, sizeof text,
                             "(%llu bytes dropped: written before the oldest the terminal keeps)\n",
                             (unsigned long long)dropped);
    }
    (void)output_as_text(bytes, n, text + at, sizeof text - at);
    SDL_LockMutex(m->lock);
    place = read_place(m, number, client);
    if (place != NULL)
    {
        place->next = total;
    }
    SDL_UnlockMutex(m->lock);
    return text_result(text, false);
}

/* True when the JSON text holds the escape \u0000 (any case of the hex digits) as a real escape:
 * the run of backslashes just before the u is odd. With an even run the last backslash is itself
 * escaped (\\u0000 is a backslash and the letters u0000). cJSON gives a string as a C string, so a
 * 0 it decodes ends the text there and the rest is lost without a word; terminal_send refuses such
 * a request instead and names the bytes field, which carries a 0 as a number. */
static bool json_has_nul_escape(const char *body)
{
    if (body == NULL)
    {
        return false;
    }
    for (const char *p = body; *p != '\0'; p++)
    {
        if (p[0] != 'u' || p == body || p[-1] != '\\' || p[1] != '0' || p[2] != '0' ||
            p[3] != '0' || p[4] != '0')
        {
            continue;
        }
        size_t run = 0;
        for (const char *q = p - 1; q >= body && *q == '\\'; q--)
        {
            run++;
        }
        if ((run & 1u) != 0u)
        {
            return true;
        }
    }
    return false;
}

/* body_nul: the request holds a real \u0000 (json_has_nul_escape). */
static cJSON *tool_send(SxConsole *con, const cJSON *args, bool body_nul)
{
    if (body_nul)
    {
        return text_result("a \\u0000 in text or paste would end the text there: send a byte 0 in "
                           "bytes (numbers 0 to 255) or the key NUL",
                           true);
    }
    /* bytes: checked whole before anything is typed, so a bad list types nothing. */
    const cJSON *bytes = cJSON_GetObjectItemCaseSensitive(args, "bytes");
    const cJSON *b;
    if (bytes != NULL && !cJSON_IsArray(bytes))
    {
        return text_result("bytes must be a list of numbers 0 to 255", true);
    }
    cJSON_ArrayForEach(b, bytes)
    {
        if (!cJSON_IsNumber(b) || b->valuedouble < 0 || b->valuedouble > 255 ||
            b->valuedouble != (double)(int)b->valuedouble)
        {
            return text_result("bytes must be a list of numbers 0 to 255", true);
        }
    }
    /* paste: the same way as the clipboard paste of the window (sx_console_paste). */
    const cJSON *paste = cJSON_GetObjectItemCaseSensitive(args, "paste");
    if (cJSON_IsString(paste) && paste->valuestring[0] != 0 &&
        sx_console_paste(con, paste->valuestring, strlen(paste->valuestring)) == 0)
    {
        return text_result("the terminal took nothing of the paste (closed)", true);
    }
    const cJSON *text = cJSON_GetObjectItemCaseSensitive(args, "text");
    if (cJSON_IsString(text))
    {
        for (const unsigned char *p = (const unsigned char *)text->valuestring; *p; p++)
        {
            if (sx_console_put_key(con, *p) != 0)
            {
                return text_result("the terminal took no more keys (closed or full)", true);
            }
        }
    }
    cJSON_ArrayForEach(b, bytes)
    {
        if (sx_console_put_key(con, (uint16_t)b->valuedouble) != 0)
        {
            return text_result("the terminal took no more keys (closed or full)", true);
        }
    }
    const cJSON *keys = cJSON_GetObjectItemCaseSensitive(args, "keys");
    const cJSON *k;
    cJSON_ArrayForEach(k, keys)
    {
        const int key = cJSON_IsString(k) ? named_key(k->valuestring) : -1;
        /* Not one of the names above: a key of the TDV 2200 (rt_keys_find_name), pressed as
         * the on-screen keyboard presses it. */
        const int tdv = (key < 0 && cJSON_IsString(k)) ? rt_keys_find_name(k->valuestring) : -1;
        if (key < 0 && tdv < 0)
        {
            return text_result("unknown key name", true);
        }
        const int rc = (key >= 0) ? sx_console_put_key(con, (uint16_t)key)
                                  : sx_console_tdv_key(con, tdv, 0);
        if (rc < 0)
        {
            return text_result("the terminal took no more keys (closed or full)", true);
        }
    }
    return text_result("sent", false);
}

/* Called with call_lock held; lets go of it while waiting for the screen. */
/* terminal_settle: wait until the screen has had no change for quiet_ms (default
 * SETTLE_DEFAULT_MS), woken by the console's change signal, never by a sleep. For pictures of a
 * program: taken when it has finished drawing, not after a fixed time. */
static cJSON *tool_settle(SxMcp *m, SxConsole *con, const cJSON *args)
{
    const cJSON *q = cJSON_GetObjectItemCaseSensitive(args, "quiet_ms");
    const uint32_t quiet = cJSON_IsNumber(q) && q->valuedouble >= 1 ? (uint32_t)q->valuedouble
                                                                    : SETTLE_DEFAULT_MS;
    const cJSON *t = cJSON_GetObjectItemCaseSensitive(args, "timeout_ms");
    const uint32_t timeout = cJSON_IsNumber(t) && t->valuedouble >= 0
                                 ? (uint32_t)t->valuedouble
                                 : WAIT_DEFAULT_MS;
    const uint64_t deadline = SDL_GetTicks() + timeout;
    char screen[SCREEN_BYTES];
    for (;;)
    {
        const uint64_t gen = screen_text(con, screen, NULL, NULL);
        const uint64_t ticks = SDL_GetTicks();
        if (ticks + quiet > deadline)
        {
            char out[SCREEN_BYTES + 64];
            (void)snprintf(out, sizeof out, "not settled in time\n%s", screen);
            return text_result(out, true);
        }
        SDL_UnlockMutex(m->call_lock);
        const int rc = sx_console_wait_change(con, gen, quiet);
        SDL_LockMutex(m->call_lock);
        if (rc < 0)
        {
            return text_result("the terminal closed", true);
        }
        if (rc == 1) /* no change for the whole quiet time */
        {
            static char out[SCREEN_BYTES + 16];
            (void)screen_text(con, screen, NULL, NULL);
            (void)snprintf(out, sizeof out, "settled\n%s", screen);
            return text_result(out, false);
        }
    }
}

static cJSON *tool_waitfor(SxMcp *m, SxConsole *con, const cJSON *args)
{
    const cJSON *want = cJSON_GetObjectItemCaseSensitive(args, "text");
    if (!cJSON_IsString(want) || want->valuestring[0] == '\0')
    {
        return text_result("text is missing", true);
    }
    const cJSON *t = cJSON_GetObjectItemCaseSensitive(args, "timeout_ms");
    const uint32_t timeout = cJSON_IsNumber(t) && t->valuedouble >= 0
                                 ? (uint32_t)t->valuedouble
                                 : WAIT_DEFAULT_MS;
    const uint64_t deadline = SDL_GetTicks() + timeout;
    char text[SCREEN_BYTES];
    for (;;)
    {
        const uint64_t gen = screen_text(con, text, NULL, NULL);
        if (strstr(text, want->valuestring) != NULL)
        {
            char out[SCREEN_BYTES + 16];
            (void)snprintf(out, sizeof out, "found\n%s", text);
            return text_result(out, false);
        }
        const uint64_t now = SDL_GetTicks();
        if (now >= deadline)
        {
            break;
        }
        SDL_UnlockMutex(m->call_lock);
        const int rc = sx_console_wait_change(con, gen, (uint32_t)(deadline - now));
        SDL_LockMutex(m->call_lock);
        if (rc < 0)
        {
            return text_result("the terminal closed", true);
        }
    }
    char out[SCREEN_BYTES + 32];
    (void)snprintf(out, sizeof out, "not found\n%s", text);
    return text_result(out, true);
}

/* Called with call_lock held; lets go of it while waiting. */
static cJSON *tool_run(SxMcp *m, SxConsole *con, SxSession *session, const cJSON *args)
{
    const cJSON *line = cJSON_GetObjectItemCaseSensitive(args, "line");
    if (session == NULL)
    {
        return text_result("this terminal has no session: run is not available", true);
    }
    if (!cJSON_IsString(line))
    {
        return text_result("line is missing", true);
    }
    const cJSON *t = cJSON_GetObjectItemCaseSensitive(args, "timeout_ms");
    const uint32_t timeout = cJSON_IsNumber(t) && t->valuedouble >= 0
                                 ? (uint32_t)t->valuedouble
                                 : WAIT_DEFAULT_MS;
    const uint64_t deadline = SDL_GetTicks() + timeout;
    char screen[SCREEN_BYTES];
    SxLineResult before;
    /* A line typed before this one (a program still running or ending) must be finished
     * first: its end would otherwise count as this line's (BUGS S51). Woken by the console's
     * change signal - the shell draws its prompt after the line is done. */
    for (;;)
    {
        const uint64_t gen = screen_text(con, screen, NULL, NULL);
        sx_session_result(session, &before);
        if (!before.in_line)
        {
            break;
        }
        const uint64_t ticks = SDL_GetTicks();
        if (ticks >= deadline)
        {
            char out[SCREEN_BYTES + 64];
            (void)snprintf(out, sizeof out, "the terminal is still busy with a line\n%s", screen);
            return text_result(out, true);
        }
        SDL_UnlockMutex(m->call_lock);
        const int rc = sx_console_wait_change(con, gen, (uint32_t)(deadline - ticks));
        SDL_LockMutex(m->call_lock);
        if (rc < 0)
        {
            return text_result("the terminal closed", true);
        }
    }
    for (const unsigned char *p = (const unsigned char *)line->valuestring; *p; p++)
    {
        if (sx_console_put_key(con, *p) != 0)
        {
            return text_result("the terminal took no more keys (closed or full)", true);
        }
    }
    if (sx_console_put_key(con, 015) != 0)
    {
        return text_result("the terminal took no more keys (closed or full)", true);
    }
    SxLineResult now;
    for (;;)
    {
        const uint64_t gen = screen_text(con, screen, NULL, NULL);
        sx_session_result(session, &now);
        if (now.lines > before.lines)
        {
            break;
        }
        const uint64_t ticks = SDL_GetTicks();
        if (ticks >= deadline)
        {
            char out[SCREEN_BYTES + 64];
            (void)snprintf(out, sizeof out, "not finished in time\n%s", screen);
            return text_result(out, true);
        }
        SDL_UnlockMutex(m->call_lock);
        const int rc = sx_console_wait_change(con, gen, (uint32_t)(deadline - ticks));
        SDL_LockMutex(m->call_lock);
        if (rc < 0)
        {
            return text_result("the terminal closed", true);
        }
    }
    (void)screen_text(con, screen, NULL, NULL);
    static char out[SCREEN_BYTES + sizeof now.text + 64];
    if (!now.ran_program)
    {
        (void)snprintf(out, sizeof out, "command\n%s", screen);
    }
    else if (now.program_ok)
    {
        (void)snprintf(out, sizeof out, "program ended\n%s", screen);
    }
    else
    {
        /* The run libraries' stop texts begin with a line end ("\n[STOP] ...", nd100x
         * nd100x_ndmon.c and nd100_run.c); left in, the reason would land on the line after
         * "program stopped:" and that line would read empty. The text itself is kept whole. */
        const char *why = now.text;
        while (*why == '\r' || *why == '\n')
        {
            why++;
        }
        (void)snprintf(out, sizeof out, "program stopped: %s\n%s", why, screen);
    }
    return text_result(out, now.ran_program && !now.program_ok);
}

/* mon_log: switch a terminal's monitor-call log on or off, and read its last file. */
static cJSON *tool_mon_log(SxSession *session, const cJSON *args)
{
    if (session == NULL)
    {
        return text_result("this terminal has no session: mon_log is not available", true);
    }
    const cJSON *on = cJSON_GetObjectItemCaseSensitive(args, "on");
    if (cJSON_IsBool(on))
    {
        sx_session_set_mon_log(session, cJSON_IsTrue(on));
    }
    const cJSON *rd = cJSON_GetObjectItemCaseSensitive(args, "read");
    if (!cJSON_IsTrue(rd))
    {
        return text_result(cJSON_IsBool(on) ? (cJSON_IsTrue(on) ? "on" : "off") : "unchanged", false);
    }
    char path[1024];
    if (sx_session_mon_log_path(session, path, sizeof path) != 0)
    {
        return text_result("no log file yet: no program has run with the log on", true);
    }
    const cJSON *mb = cJSON_GetObjectItemCaseSensitive(args, "max_bytes");
    long max = (cJSON_IsNumber(mb) && mb->valuedouble > 0) ? (long)mb->valuedouble : 65536L;
    if (max > 4L * 1024L * 1024L)
    {
        max = 4L * 1024L * 1024L;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL)
    {
        return text_result("the log file cannot be opened", true);
    }
    (void)fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    const long from = (size > max) ? size - max : 0;
    (void)fseek(f, from, SEEK_SET);
    const size_t head = strlen(path) + 64u;
    char *buf = malloc((size_t)(size - from) + head + 1u);
    if (buf == NULL)
    {
        (void)fclose(f);
        return text_result("no memory for the log", true);
    }
    int k = snprintf(buf, head, "%s%s\n", path, from > 0 ? " (the end of it)" : "");
    const size_t got = fread(buf + k, 1, (size_t)(size - from), f);
    (void)fclose(f);
    buf[(size_t)k + got] = '\0';
    cJSON *r = text_result(buf, false);
    free(buf);
    return r;
}

/* system_info: the About window's text (sysinfo.h), made on this thread. */
static cJSON *tool_system_info(void)
{
    static char text[SX_SYSINFO_TEXT_MAX]; /* calls run one at a time (call_lock) */
    (void)sx_sysinfo_text(text, sizeof text);
    return text_result(text, false);
}

static cJSON *tool_tasks(SxMcp *m)
{
    enum
    {
        ROWS = 64,
        COLS = 100
    };
    static char grid[ROWS * COLS];
    char text[ROWS * (COLS + 1) + 1];
    size_t n = 0;
    const int rows = (m->tasks != NULL) ? sx_tasks_format(m->tasks, SX_TASKS_ALL_SESSIONS, "", grid, ROWS, COLS) : 0;
    for (int r = 0; r < rows; r++)
    {
        int len = COLS;
        while (len > 0 && grid[r * COLS + len - 1] == ' ')
        {
            len--;
        }
        memcpy(text + n, grid + r * COLS, (size_t)len);
        n += (size_t)len;
        text[n++] = '\n';
    }
    text[n] = '\0';
    return text_result(text, false);
}

/* The tools that change the desktop: done by the program on its UI thread (SxMcpHost). */
static cJSON *tool_desktop(SxMcp *m, const char *n, const cJSON *args)
{
    SDL_LockMutex(m->lock);
    const SxMcpHost host = m->host;
    SDL_UnlockMutex(m->lock);
    char text[64];
    if (strcmp(n, "terminal_open") == 0)
    {
        if (host.open_terminal == NULL)
        {
            return text_result("terminal_open is not available", true);
        }
        const int number = host.open_terminal(host.ctx);
        if (number < 0)
        {
            return text_result("no terminal was opened", true);
        }
        (void)snprintf(text, sizeof text, "%d", number);
        return text_result(text, false);
    }
    if (strcmp(n, "terminal_close") == 0)
    {
        const cJSON *tn = cJSON_GetObjectItemCaseSensitive(args, "terminal");
        if (host.close_terminal == NULL)
        {
            return text_result("terminal_close is not available", true);
        }
        if (!cJSON_IsNumber(tn) || host.close_terminal(host.ctx, tn->valueint) != 0)
        {
            return text_result("no such terminal", true);
        }
        return text_result("closed", false);
    }
    if (strcmp(n, "terminal_emulation") == 0)
    {
        const cJSON *tn = cJSON_GetObjectItemCaseSensitive(args, "terminal");
        const cJSON *em = cJSON_GetObjectItemCaseSensitive(args, "emulation");
        char answer[128];
        if (host.terminal_emulation == NULL)
        {
            return text_result("terminal_emulation is not available", true);
        }
        if (!cJSON_IsNumber(tn))
        {
            return text_result("terminal_emulation: terminal is missing", true);
        }
        (void)snprintf(answer, sizeof answer, "no terminal %d", tn->valueint);
        const int rc = host.terminal_emulation(host.ctx, tn->valueint,
                                               cJSON_IsString(em) ? em->valuestring : "", answer,
                                               sizeof answer);
        return text_result(answer, rc != 0);
    }
    if (strcmp(n, "console_login") == 0)
    {
        const cJSON *tn = cJSON_GetObjectItemCaseSensitive(args, "terminal");
        char answer[128];
        if (host.console_login == NULL)
        {
            return text_result("console_login is not available", true);
        }
        if (!cJSON_IsNumber(tn))
        {
            return text_result("console_login: terminal is missing", true);
        }
        (void)snprintf(answer, sizeof answer, "no terminal %d", tn->valueint);
        const int rc = host.console_login(host.ctx, tn->valueint, answer, sizeof answer);
        return text_result(answer, rc != 0);
    }
    if (host.quit == NULL || host.quit(host.ctx) != 0)
    {
        return text_result("quit is not available", true);
    }
    return text_result("quitting", false);
}

/* A string argument, "" when it is missing. */
static const char *string_arg(const cJSON *args, const char *name)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(args, name);
    return cJSON_IsString(v) ? v->valuestring : "";
}

/* Overwrite a text, also when nobody reads it any more. */
static void wipe_text(char *s, size_t n)
{
    volatile char *p = s;
    for (size_t i = 0; i < n; i++)
    {
        p[i] = '\0';
    }
}

/* The tools of the log-in sessions: done by the program (SxMcpHost). */
static cJSON *tool_session(SxMcp *m, const char *n, const cJSON *args)
{
    SDL_LockMutex(m->lock);
    const SxMcpHost host = m->host;
    SDL_UnlockMutex(m->lock);
    char text[4096];
    (void)snprintf(text, sizeof text, "%s is not available", n);
    int rc = -1;
    if (strcmp(n, "session_list") == 0)
    {
        rc = (host.session_list != NULL) ? host.session_list(host.ctx, text, sizeof text) : -1;
    }
    else if (strcmp(n, "lock") == 0)
    {
        rc = (host.lock != NULL) ? host.lock(host.ctx, text, sizeof text) : -1;
    }
    else if (strcmp(n, "logout") == 0)
    {
        rc = (host.logout != NULL)
                 ? host.logout(host.ctx, string_arg(args, "answer"), text, sizeof text)
                 : -1;
    }
    else if (strcmp(n, "login") == 0)
    {
        rc = (host.login != NULL) ? host.login(host.ctx, string_arg(args, "user"),
                                               string_arg(args, "password"), text, sizeof text)
                                  : -1;
    }
    else if (strcmp(n, "shutdown") == 0)
    {
        rc = (host.shutdown != NULL)
                 ? host.shutdown(host.ctx, string_arg(args, "answer"), string_arg(args, "user"),
                                 string_arg(args, "password"), text, sizeof text)
                 : -1;
    }
    else if (strncmp(n, "service_", 8) == 0)
    {
        /* The value goes where a stop's answer goes: mode for set_mode, after for depends. */
        const char *key = (strcmp(n, "service_set_mode") == 0)       ? "mode"
                          : (strcmp(n, "service_depends") == 0)      ? "after"
                          : (strcmp(n, "service_set_settings") == 0) ? "settings"
                          : (strcmp(n, "service_set_comment") == 0)  ? "comment"
                                                                     : "answer";
        const char *value = string_arg(args, key);
        rc = (host.service != NULL) ? host.service(host.ctx, n + 8, string_arg(args, "name"),
                                                   value, text, sizeof text)
                                    : -1;
    }
    cJSON *typed = cJSON_GetObjectItemCaseSensitive(args, "password");
    if (cJSON_IsString(typed))
    {
        wipe_text(typed->valuestring, strlen(typed->valuestring));
    }
    return text_result(text, rc != 0);
}

/* The tools for the user guide's pictures: done by the program on its UI thread (SxMcpHost). */
static cJSON *tool_picture(SxMcp *m, const char *n, const cJSON *args)
{
    SDL_LockMutex(m->lock);
    const SxMcpHost host = m->host;
    SDL_UnlockMutex(m->lock);
    char text[4096];
    (void)snprintf(text, sizeof text, "%s is not available", n);
    int rc = -1;
    if (strcmp(n, "screenshot") == 0)
    {
        if (host.screenshot != NULL && string_arg(args, "path")[0] == '\0')
        {
            (void)snprintf(text, sizeof text, "screenshot: path is missing");
        }
        else if (host.screenshot != NULL)
        {
            rc = host.screenshot(host.ctx, string_arg(args, "path"), string_arg(args, "window"),
                                 text, sizeof text);
        }
    }
    else if (strcmp(n, "menu_open") == 0)
    {
        rc = (host.menu_open != NULL)
                 ? host.menu_open(host.ctx, string_arg(args, "row"), text, sizeof text)
                 : -1;
    }
    else if (strcmp(n, "window_place") == 0)
    {
        static const char *const NAMES[4] = {"x", "y", "w", "h"};
        int v[4] = {0, 0, 0, 0};
        bool all = true;
        for (size_t i = 0; i < 4u; i++)
        {
            const cJSON *a = cJSON_GetObjectItemCaseSensitive(args, NAMES[i]);
            all = all && cJSON_IsNumber(a);
            v[i] = cJSON_IsNumber(a) ? a->valueint : 0;
        }
        if (host.window_place != NULL && !all)
        {
            (void)snprintf(text, sizeof text, "window_place: x, y, w and h are all needed");
        }
        else if (host.window_place != NULL)
        {
            rc = host.window_place(host.ctx, string_arg(args, "window"), v[0], v[1], v[2], v[3],
                                   text, sizeof text);
        }
    }
    else
    {
        rc = (host.window_list != NULL) ? host.window_list(host.ctx, text, sizeof text) : -1;
    }
    return text_result(text, rc != 0);
}

/* The window tools (windows, window_*): done by the program on its UI thread (window_act). */
static cJSON *tool_window(SxMcp *m, const char *n, const cJSON *args)
{
    SDL_LockMutex(m->lock);
    const SxMcpHost host = m->host;
    SDL_UnlockMutex(m->lock);
    static char text[65536]; /* tool calls run one at a time (call_lock) */
    (void)snprintf(text, sizeof text, "%s is not available", n);
    const char *action = (strcmp(n, "windows") == 0)     ? "list"
                         : (strcmp(n, "menu_show") == 0) ? "menu"
                                                         : n + 7; /* after "window_" */
    if (strcmp(action, "drag") == 0)
    {
        /* drag: x, y, to_x, to_y, all needed (desktop pixels) */
        static const char *const DRAG[4] = {"x", "y", "to_x", "to_y"};
        int at[4] = {0, 0, 0, 0};
        for (size_t i = 0; i < 4u; i++)
        {
            const cJSON *a = cJSON_GetObjectItemCaseSensitive(args, DRAG[i]);
            if (!cJSON_IsNumber(a))
            {
                return text_result("window_drag: x, y, to_x and to_y are all needed", true);
            }
            at[i] = a->valueint;
        }
        const int rc = (host.window_act != NULL)
                           ? host.window_act(host.ctx, action, "", "", NULL, 0, at, text,
                                             sizeof text)
                           : -1;
        return text_result(text, rc != 0);
    }
    const char *keys[64];
    size_t key_count = 0;
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(args, "keys");
    const cJSON *k = NULL;
    cJSON_ArrayForEach(k, list)
    {
        if (!cJSON_IsString(k) || key_count >= sizeof keys / sizeof keys[0])
        {
            return text_result("window_type: keys must be at most 64 key names", true);
        }
        keys[key_count++] = k->valuestring;
    }
    /* click: x, y, clicks, button; scroll: x, y, steps */
    const bool scroll = strcmp(action, "scroll") == 0;
    const char *const names[4] = {"x", "y", scroll ? "steps" : "clicks", "button"};
    int nums[4] = {0, 0, 1, 1};
    for (size_t i = 0; i < 4u; i++)
    {
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(args, names[i]);
        if (cJSON_IsNumber(a))
        {
            nums[i] = a->valueint;
        }
        else if ((i < 2u && (scroll || strcmp(action, "click") == 0)) || (i == 2u && scroll))
        {
            (void)snprintf(text, sizeof text, "%s: x, y%s are needed", n,
                           scroll ? " and steps" : "");
            return text_result(text, true);
        }
    }
    const int rc = (host.window_act != NULL)
                       ? host.window_act(host.ctx, action, string_arg(args, "window"),
                                         string_arg(args, "text"), keys, key_count, nums, text,
                                         sizeof text)
                       : -1;
    return text_result(text, rc != 0);
}

/* The VM manager's tools: done by the program (SxMcpHost.vm), which calls sx_vm_act. */
static cJSON *tool_vm(SxMcp *m, const char *n, const cJSON *args)
{
    SDL_LockMutex(m->lock);
    const SxMcpHost host = m->host;
    SDL_UnlockMutex(m->lock);
    static char text[8192]; /* tool calls run one at a time (call_lock) */
    (void)snprintf(text, sizeof text, "%s is not available", n);
    const int rc = (host.vm != NULL) ? host.vm(host.ctx, n + 3, string_arg(args, "name"),
                                               string_arg(args, "text"), text, sizeof text)
                                     : -1;
    return text_result(text, rc != 0);
}

/* disc_mount, disc_unmount, disc_list: the disc drives, through the host (host/sx_discs.h). */
static cJSON *tool_disc(SxMcp *m, const char *n, const cJSON *args)
{
    SDL_LockMutex(m->lock);
    const SxMcpHost host = m->host;
    SDL_UnlockMutex(m->lock);
    static char text[8192]; /* tool calls run one at a time (call_lock) */
    (void)snprintf(text, sizeof text, "%s is not available", n);
    const cJSON *unit = cJSON_GetObjectItemCaseSensitive(args, "unit");
    if (strcmp(n, "disc_list") != 0 && !cJSON_IsNumber(unit))
    {
        return text_result("unit: a number is needed", true);
    }
    const int rc = (host.disc != NULL)
                       ? host.disc(host.ctx, n + 5, string_arg(args, "device"),
                                   cJSON_IsNumber(unit) ? unit->valueint : 0, string_arg(args, "image"), text,
                                   sizeof text)
                       : -1;
    return text_result(text, rc != 0);
}

/* inspect and network: read-only text of ndmonlib's records, made by the host on the kernel
 * thread (apps/inspector.h, apps/network_tool.h). */
static cJSON *tool_records(SxMcp *m, const char *n, const cJSON *args)
{
    SDL_LockMutex(m->lock);
    const SxMcpHost host = m->host;
    SDL_UnlockMutex(m->lock);
    static char text[131072]; /* tool calls run one at a time (call_lock) */
    (void)snprintf(text, sizeof text, "%s is not available", n);
    int rc = -1;
    if (strcmp(n, "inspect") == 0 && host.inspect != NULL)
    {
        rc = host.inspect(host.ctx, string_arg(args, "group"), text, sizeof text);
    }
    else if (strcmp(n, "network") == 0 && host.network != NULL)
    {
        rc = host.network(host.ctx, text, sizeof text);
    }
    return text_result(text, rc != 0);
}

/* help_search and help_show: the SINTRAN help (sx_help.h), read only, no desktop needed. */
static cJSON *tool_help(const char *n, const cJSON *args)
{
    const SxHelp *h = sx_help_shared();
    if (h == NULL)
    {
        return text_result("the help could not be made: no memory", true);
    }
    static char text[131072]; /* tool calls run one at a time (call_lock) */
    if (strcmp(n, "help_search") == 0)
    {
        const char *query = string_arg(args, "query");
        static size_t found[4096];
        const size_t count = sx_help_search(h, (query != NULL) ? query : "", found, 4096);
        size_t at = 0;
        text[0] = '\0';
        for (size_t i = 0; i < count && at + 128 < sizeof text; i++)
        {
            char row[128];
            (void)sx_help_row(sx_help_at(h, found[i]), row, sizeof row);
            const int w = snprintf(text + at, sizeof text - at, "%s\n", row);
            at += (w > 0) ? (size_t)w : 0;
        }
        if (count == 0)
        {
            (void)snprintf(text, sizeof text, "nothing found");
        }
        return text_result(text, false);
    }
    const char *name = string_arg(args, "name");
    if (name == NULL || name[0] == '\0')
    {
        return text_result("help_show: give the name of a command", true);
    }
    const int at = sx_help_find(h, name);
    if (at == SX_LOOKUP_NONE)
    {
        /* not a command of the @ prompt: a service program or ND-500 monitor command by its name */
        size_t found = 0;
        if (sx_help_search(h, name, &found, 1) == 1 &&
            strcasecmp(sx_help_at(h, found)->name, name) == 0)
        {
            (void)sx_help_describe(h, found, 0, text, sizeof text);
            return text_result(text, false);
        }
        (void)snprintf(text, sizeof text, "help_show: no command is called %.80s", name);
        return text_result(text, true);
    }
    if (at == SX_LOOKUP_AMBIGUOUS)
    {
        char fits[4096];
        (void)sx_help_fits(h, name, fits, sizeof fits);
        (void)snprintf(text, sizeof text, "help_show: %.80s fits more than one command: %s", name,
                       fits);
        return text_result(text, true);
    }
    (void)sx_help_describe(h, (size_t)at, 0, text, sizeof text);
    return text_result(text, false);
}

static bool is_session_tool(const char *n)
{
    return strcmp(n, "session_list") == 0 || strcmp(n, "lock") == 0 || strcmp(n, "login") == 0 ||
           strcmp(n, "logout") == 0 || strcmp(n, "shutdown") == 0 ||
           strcmp(n, "service_list") == 0 || strcmp(n, "service_start") == 0 ||
           strcmp(n, "service_stop") == 0 || strcmp(n, "service_set_mode") == 0 ||
           strcmp(n, "service_depends") == 0 || strcmp(n, "service_show") == 0 ||
           strcmp(n, "service_set_settings") == 0 || strcmp(n, "service_set_comment") == 0;
}

/* body_nul: the request's JSON text holds a real \u0000 (json_has_nul_escape), for terminal_send. */
static cJSON *call_tool(SxMcp *m, const cJSON *params, uint64_t client, bool body_nul)
{
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(params, "name");
    const cJSON *args = cJSON_GetObjectItemCaseSensitive(params, "arguments");
    if (!cJSON_IsString(name))
    {
        return NULL;
    }
    const char *n = name->valuestring;
    SDL_LockMutex(m->call_lock);
    cJSON *res = NULL;
    if (strcmp(n, "terminal_list") == 0)
    {
        res = tool_terminal_list(m);
    }
    else if (strcmp(n, "tasks_list") == 0)
    {
        res = tool_tasks(m);
    }
    else if (strcmp(n, "system_info") == 0)
    {
        res = tool_system_info();
    }
    else if (strcmp(n, "terminal_open") == 0 || strcmp(n, "terminal_close") == 0 ||
             strcmp(n, "terminal_emulation") == 0 || strcmp(n, "console_login") == 0 ||
             strcmp(n, "quit") == 0)
    {
        res = tool_desktop(m, n, args);
    }
    else if (strcmp(n, "help_search") == 0 || strcmp(n, "help_show") == 0)
    {
        res = tool_help(n, args);
    }
    else if (strncmp(n, "disc_", 5) == 0)
    {
        res = tool_disc(m, n, args);
    }
    else if (strncmp(n, "vm_", 3) == 0)
    {
        res = tool_vm(m, n, args);
    }
    else if (strcmp(n, "inspect") == 0 || strcmp(n, "network") == 0)
    {
        res = tool_records(m, n, args);
    }
    else if (is_session_tool(n))
    {
        res = tool_session(m, n, args);
    }
    else if (strcmp(n, "screenshot") == 0 || strcmp(n, "menu_open") == 0 ||
             strcmp(n, "window_list") == 0 || strcmp(n, "window_place") == 0)
    {
        res = tool_picture(m, n, args);
    }
    else if (strcmp(n, "windows") == 0 || strcmp(n, "window_raise") == 0 ||
             strcmp(n, "window_close") == 0 || strcmp(n, "window_type") == 0 ||
             strcmp(n, "window_click") == 0 || strcmp(n, "window_read") == 0 ||
             strcmp(n, "window_scroll") == 0 || strcmp(n, "window_drag") == 0 ||
             strcmp(n, "menu_show") == 0 || strcmp(n, "window_boxes") == 0)
    {
        res = tool_window(m, n, args);
    }
    else if (sx_mcp_is_step_tool(n))
    {
        SDL_LockMutex(m->lock);
        const SxMcpHost host = m->host;
        SDL_UnlockMutex(m->lock);
        static char text[65536]; /* tool calls run one at a time (call_lock) */
        const int rc = sx_mcp_steps(&host, n, args, text, sizeof text);
        /* Passwords are not kept in the request after use (as tool_session does). */
        static const char *const SECRET[3] = {"old", "new", "again"};
        for (size_t i = 0; strcmp(n, "password_change") == 0 && i < 3u; i++)
        {
            const cJSON *s = cJSON_GetObjectItemCaseSensitive(args, SECRET[i]);
            if (cJSON_IsString(s))
            {
                wipe_text(s->valuestring, strlen(s->valuestring));
            }
        }
        res = text_result(text, rc != 0);
    }
    else if (strcmp(n, "mon_log") == 0)
    {
        const cJSON *tn = cJSON_GetObjectItemCaseSensitive(args, "terminal");
        const int number = cJSON_IsNumber(tn) ? tn->valueint : 0;
        SxSession *session = NULL;
        SxConsole *con = term_take(m, number, &session);
        if (con == NULL)
        {
            res = text_result("no such terminal", true);
        }
        else
        {
            res = tool_mon_log(session, args);
            term_give_back(m, number);
        }
    }
    else if (strcmp(n, "run") == 0)
    {
        const cJSON *tn = cJSON_GetObjectItemCaseSensitive(args, "terminal");
        const int number = cJSON_IsNumber(tn) ? tn->valueint : 0;
        SxSession *session = NULL;
        SxConsole *con = term_take(m, number, &session);
        if (con == NULL)
        {
            res = text_result("no such terminal", true);
        }
        else
        {
            res = tool_run(m, con, session, args);
            term_give_back(m, number);
        }
    }
    else if (strcmp(n, "terminal_readscreen") == 0 || strcmp(n, "terminal_send") == 0 ||
             strcmp(n, "terminal_waitfor") == 0 || strcmp(n, "terminal_output") == 0 ||
             strcmp(n, "terminal_settle") == 0 || strcmp(n, "terminal_read_new") == 0 ||
             strcmp(n, "terminal_keywait") == 0)
    {
        const cJSON *tn = cJSON_GetObjectItemCaseSensitive(args, "terminal");
        const int number = cJSON_IsNumber(tn) ? tn->valueint : 0;
        SxConsole *con = term_take(m, number, NULL);
        if (con == NULL)
        {
            res = text_result("no such terminal", true);
        }
        else
        {
            if (strcmp(n, "terminal_read_new") == 0)
            {
                res = tool_read_new(m, con, number, client);
            }
            else if (strcmp(n, "terminal_keywait") == 0)
            {
                res = text_result(sx_console_reader_waiting(con) ? "waiting" : "not waiting", false);
            }
            else if (n[9] == 'r')
            {
                res = tool_readscreen(con);
            }
            else if (n[9] == 'o')
            {
                res = tool_output(con, args);
            }
            else if (strcmp(n, "terminal_settle") == 0)
            {
                res = tool_settle(m, con, args);
            }
            else if (n[9] == 's')
            {
                res = tool_send(con, args, body_nul);
            }
            else
            {
                res = tool_waitfor(m, con, args);
            }
            term_give_back(m, number);
        }
    }
    SDL_UnlockMutex(m->call_lock);
    return res;
}

/* ---- JSON-RPC ---- */

static cJSON *rpc_error(const cJSON *id, int code, const char *message)
{
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "jsonrpc", "2.0");
    cJSON_AddItemToObject(r, "id", id != NULL ? cJSON_Duplicate(id, true) : cJSON_CreateNull());
    cJSON *e = cJSON_AddObjectToObject(r, "error");
    cJSON_AddNumberToObject(e, "code", code);
    cJSON_AddStringToObject(e, "message", message);
    return r;
}

static cJSON *rpc_result(const cJSON *id, cJSON *result)
{
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "jsonrpc", "2.0");
    cJSON_AddItemToObject(r, "id", cJSON_Duplicate(id, true));
    cJSON_AddItemToObject(r, "result", result);
    return r;
}

/* Returns the answer, or NULL for a notification (no answer). */
/* One JSON-RPC request of the client "client" (its Mcp-Session-Id, 0: none). initialize gives
 * the client a new id in *issued (0 otherwise), sent back as the Mcp-Session-Id header. */
static cJSON *handle_rpc(SxMcp *m, const char *body, uint64_t client, uint64_t *issued)
{
    *issued = 0;
    cJSON *req = cJSON_Parse(body);
    if (req == NULL)
    {
        return rpc_error(NULL, -32700, "parse error");
    }
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(req, "id");
    const cJSON *method = cJSON_GetObjectItemCaseSensitive(req, "method");
    const cJSON *params = cJSON_GetObjectItemCaseSensitive(req, "params");
    cJSON *answer = NULL;
    if (!cJSON_IsString(method))
    {
        answer = rpc_error(id, -32600, "invalid request");
    }
    else if (id == NULL)
    {
        answer = NULL; /* a notification, such as notifications/initialized */
    }
    else if (strcmp(method->valuestring, "initialize") == 0)
    {
        cJSON *res = cJSON_CreateObject();
        const cJSON *pv = cJSON_GetObjectItemCaseSensitive(params, "protocolVersion");
        cJSON_AddStringToObject(res, "protocolVersion",
                                cJSON_IsString(pv) ? pv->valuestring : "2025-06-18");
        cJSON *caps = cJSON_AddObjectToObject(res, "capabilities");
        (void)cJSON_AddObjectToObject(caps, "tools");
        cJSON *info = cJSON_AddObjectToObject(res, "serverInfo");
        cJSON_AddStringToObject(info, "name", "sintranx");
        cJSON_AddStringToObject(info, "version", "0.1.0");
        SDL_LockMutex(m->lock);
        *issued = ++m->last_client;
        SDL_UnlockMutex(m->lock);
        answer = rpc_result(id, res);
    }
    else if (strcmp(method->valuestring, "ping") == 0)
    {
        answer = rpc_result(id, cJSON_CreateObject());
    }
    else if (strcmp(method->valuestring, "tools/list") == 0)
    {
        cJSON *res = cJSON_CreateObject();
        cJSON *tools = cJSON_AddArrayToObject(res, "tools");
        for (size_t i = 0; i < TOOL_COUNT; i++)
        {
            cJSON *t = cJSON_CreateObject();
            cJSON_AddStringToObject(t, "name", TOOLS[i].name);
            cJSON_AddStringToObject(t, "description", TOOLS[i].description);
            cJSON_AddItemToObject(t, "inputSchema", cJSON_Parse(TOOLS[i].schema));
            cJSON_AddItemToArray(tools, t);
        }
        answer = rpc_result(id, res);
    }
    else if (strcmp(method->valuestring, "tools/call") == 0)
    {
        cJSON *res = call_tool(m, params, client, json_has_nul_escape(body));
        answer = (res != NULL) ? rpc_result(id, res) : rpc_error(id, -32602, "unknown tool");
    }
    else
    {
        answer = rpc_error(id, -32601, "method not found");
    }
    cJSON_Delete(req);
    return answer;
}

/* ---- HTTP ---- */

static bool send_all(SxSock fd, const char *p, size_t n)
{
    while (n > 0)
    {
        const ptrdiff_t w = sx_net_send(fd, p, n);
        if (w <= 0)
        {
            return false;
        }
        p += w;
        n -= (size_t)w;
    }
    return true;
}

/* session: the Mcp-Session-Id header to send (the answer to initialize), 0: none. */
static bool send_response(SxSock fd, const char *status, const char *body, uint64_t session)
{
    char head[256];
    char id[64] = "";
    if (session != 0)
    {
        (void)snprintf(id, sizeof id, "Mcp-Session-Id: %llu\r\n", (unsigned long long)session);
    }
    const size_t blen = (body != NULL) ? strlen(body) : 0;
    const int hn = snprintf(head, sizeof head,
                            "HTTP/1.1 %s\r\nContent-Type: application/json\r\n"
                            "%sContent-Length: %zu\r\n\r\n",
                            status, id, blen);
    return hn > 0 && send_all(fd, head, (size_t)hn) && (blen == 0 || send_all(fd, body, blen));
}

/* Read one request: headers, then Content-Length bytes of body. Returns the body (malloc'd,
 * NUL-ended) or NULL at the end of the connection; *method_out gets "POST" or another word,
 * *path_ok whether the path is /mcp, *client the Mcp-Session-Id header (0: none). */
static char *read_request(SxSock fd, char *buf, size_t *have, size_t cap, char *method_out,
                          bool *path_ok, uint64_t *client)
{
    *client = 0;
    char *end = NULL;
    for (;;)
    {
        buf[*have] = '\0';
        end = strstr(buf, "\r\n\r\n");
        if (end != NULL)
        {
            break;
        }
        if (*have >= cap - 1)
        {
            return NULL;
        }
        const ptrdiff_t r = sx_net_recv(fd, buf + *have, cap - 1 - *have);
        if (r <= 0)
        {
            return NULL;
        }
        *have += (size_t)r;
    }
    const size_t head_len = (size_t)(end - buf) + 4;
    (void)sscanf(buf, "%7s", method_out);
    const char *sp = strchr(buf, ' ');
    *path_ok = sp != NULL && strncmp(sp + 1, "/mcp", 4) == 0 &&
               (sp[5] == ' ' || sp[5] == '?' || sp[5] == '/');
    size_t body_len = 0;
    for (const char *h = buf; h < end; h = strstr(h, "\r\n") + 2)
    {
        if (strncasecmp(h, "Content-Length:", 15) == 0)
        {
            body_len = (size_t)strtoul(h + 15, NULL, 10);
        }
        if (strncasecmp(h, "Mcp-Session-Id:", 15) == 0)
        {
            *client = (uint64_t)strtoull(h + 15, NULL, 10);
        }
        if (strstr(h, "\r\n") == NULL)
        {
            break;
        }
    }
    if (body_len > MAX_REQUEST)
    {
        return NULL;
    }
    char *body = malloc(body_len + 1);
    if (body == NULL)
    {
        return NULL;
    }
    size_t got = *have - head_len;
    if (got > body_len)
    {
        got = body_len;
    }
    memcpy(body, buf + head_len, got);
    while (got < body_len)
    {
        const ptrdiff_t r = sx_net_recv(fd, body + got, body_len - got);
        if (r <= 0)
        {
            free(body);
            return NULL;
        }
        got += (size_t)r;
    }
    body[body_len] = '\0';
    /* Keep what came after this request for the next one. */
    const size_t used = head_len + got;
    const size_t rest = (*have > used) ? *have - used : 0;
    memmove(buf, buf + used, rest);
    *have = rest;
    return body;
}

static int SDLCALL conn_thread(void *arg)
{
    Conn *c = arg;
    SxMcp *m = c->m;
    static _Thread_local char buf[16384];
    size_t have = 0;
    for (;;)
    {
        char method[8] = "";
        bool path_ok = false;
        uint64_t client = 0;
        char *body = read_request(c->fd, buf, &have, sizeof buf, method, &path_ok, &client);
        if (body == NULL)
        {
            break;
        }
        bool ok;
        if (!path_ok)
        {
            ok = send_response(c->fd, "404 Not Found", "", 0);
        }
        else if (strcmp(method, "POST") != 0)
        {
            ok = send_response(c->fd, "405 Method Not Allowed", "", 0);
        }
        else
        {
            uint64_t issued = 0;
            cJSON *answer = handle_rpc(m, body, client, &issued);
            if (answer == NULL)
            {
                ok = send_response(c->fd, "202 Accepted", "", 0);
            }
            else
            {
                char *text = cJSON_PrintUnformatted(answer);
                ok = text != NULL && send_response(c->fd, "200 OK", text, issued);
                cJSON_free(text);
                cJSON_Delete(answer);
            }
        }
        wipe_text(body, strlen(body)); /* it may hold a password (tool login) */
        free(body);
        if (!ok)
        {
            break;
        }
    }
    SDL_LockMutex(m->lock);
    for (int i = 0; i < m->conn_count; i++)
    {
        if (m->conn_fds[i] == c->fd)
        {
            m->conn_fds[i] = m->conn_fds[--m->conn_count];
            break;
        }
    }
    sx_net_close(c->fd);
    m->threads_running--;
    SDL_BroadcastCondition(m->thread_ended);
    SDL_UnlockMutex(m->lock);
    free(c);
    return 0;
}

static int SDLCALL accept_thread(void *arg)
{
    SxMcp *m = arg;
    while (!m->stopping)
    {
        if (sx_net_wait_input(m->listen_fd, 200) <= 0)
        {
            continue;
        }
        const SxSock fd = sx_net_accept(m->listen_fd);
        if (fd < 0)
        {
            continue;
        }
        Conn *c = malloc(sizeof *c);
        SDL_LockMutex(m->lock);
        const bool room = c != NULL && m->conn_count < (int)(sizeof m->conn_fds / sizeof m->conn_fds[0]);
        if (room)
        {
            m->conn_fds[m->conn_count++] = fd;
            m->threads_running++;
        }
        SDL_UnlockMutex(m->lock);
        if (!room)
        {
            free(c);
            sx_net_close(fd);
            continue;
        }
        c->m = m;
        c->fd = fd;
        SDL_Thread *t = SDL_CreateThread(conn_thread, "mcp-conn", c);
        if (t == NULL)
        {
            SDL_LockMutex(m->lock);
            m->conn_count--;
            m->threads_running--;
            SDL_UnlockMutex(m->lock);
            sx_net_close(fd);
            free(c);
            continue;
        }
        SDL_DetachThread(t);
    }
    return 0;
}

SxMcp *sx_mcp_start(uint16_t port, SxTasks *tasks, char *why, size_t whyn)
{
    return sx_mcp_start_at("127.0.0.1", port, tasks, why, whyn);
}

SxMcp *sx_mcp_start_at(const char *address, uint16_t port, SxTasks *tasks, char *why,
                       size_t whyn)
{
    if (why == NULL || whyn == 0)
    {
        return NULL;
    }
    why[0] = '\0';
    SxMcp *m = calloc(1, sizeof *m);
    if (m == NULL)
    {
        (void)snprintf(why, whyn, "out of memory");
        return NULL;
    }
    m->tasks = tasks;
    m->lock = SDL_CreateMutex();
    m->call_lock = SDL_CreateMutex();
    m->released = SDL_CreateCondition();
    m->thread_ended = SDL_CreateCondition();
    m->listen_fd = SX_SOCK_NONE;
    if (m->lock == NULL || m->call_lock == NULL || m->released == NULL || m->thread_ended == NULL)
    {
        (void)snprintf(why, whyn, "%s", SDL_GetError());
        sx_mcp_stop(m);
        return NULL;
    }
    m->listen_fd = sx_net_listen(address, port, why, whyn);
    if (m->listen_fd < 0)
    {
        sx_mcp_stop(m);
        return NULL;
    }
    m->accept_thread = SDL_CreateThread(accept_thread, "mcp", m);
    if (m->accept_thread == NULL)
    {
        (void)snprintf(why, whyn, "thread: %s", SDL_GetError());
        sx_mcp_stop(m);
        return NULL;
    }
    return m;
}

void sx_mcp_set_host(SxMcp *m, const SxMcpHost *host)
{
    if (m == NULL)
    {
        return;
    }
    SDL_LockMutex(m->lock);
    if (host != NULL)
    {
        m->host = *host;
    }
    else
    {
        memset(&m->host, 0, sizeof m->host);
    }
    SDL_UnlockMutex(m->lock);
}

uint16_t sx_mcp_port(const SxMcp *m)
{
    if (m == NULL)
    {
        return 0;
    }
    return sx_net_local_port(m->listen_fd);
}

void sx_mcp_stop(SxMcp *m)
{
    if (m == NULL)
    {
        return;
    }
    m->stopping = 1;
    if (m->accept_thread != NULL)
    {
        SDL_WaitThread(m->accept_thread, NULL);
    }
    sx_net_close(m->listen_fd);
    if (m->lock != NULL)
    {
        SDL_LockMutex(m->lock);
        for (int i = 0; i < m->conn_count; i++)
        {
            sx_net_shutdown(m->conn_fds[i]); /* the connection's read returns */
        }
        while (m->threads_running > 0)
        {
            SDL_WaitCondition(m->thread_ended, m->lock);
        }
        SDL_UnlockMutex(m->lock);
    }
    SDL_DestroyCondition(m->thread_ended);
    SDL_DestroyCondition(m->released);
    SDL_DestroyMutex(m->call_lock);
    SDL_DestroyMutex(m->lock);
    free(m);
}
