# Scripting sintranx from outside

Next: terminal_waitidle. Built since: the `run` tool (types a line, waits until the shell finished it, says how it ended).

Built: the server on 127.0.0.1:5800 (`src/mcp/mcp.h`) with terminal_list, terminal_send,
terminal_waitfor, terminal_readscreen, tasks_list, terminal_open, terminal_close and quit
(the last three done by the UI thread through a request queue in `src/app/main.c`); the Python client `src/tools/sintranx_mcp.py`;
the ctest entry mcp_app, which drives the real program through it.

Owner request (2026-12-01): sintranx must be scriptable from outside, perhaps as nd100x is from
Python. Analysis of nd100x and RetroTerm below; nothing built yet.

## How it is done today elsewhere (read 2026-12-01)

- **nd100x** (`tools/nd100x_expect.py` in nd100x): Python starts nd100x with `--pipe`.
  Keys go in on standard input and the terminal comes back on standard output. A line framed
  `0xFF <command> \n` on the same pipe is a control command (mount, eject); the answers come on
  standard error. Calls: `expect`, `send`, `sendline`, `login`, `command`, `answer`, `settle`.
  Its limits:
  - it matches a stream of bytes, not a screen;
  - only one client can use it;
  - `wait_quiet` and `settle` sleep;
  - nd100x has no MCP or other structured control channel (its debugger speaks DAP).
- **RetroTerm**: an MCP server inside the desktop program (TCP port 5715, HTTP `/mcp`), with UI
  changes going through the UI thread.
  - Its tools are `terminal_open`, `terminal_close`, `terminal_list` and `terminal_run_script`,
    plus one `terminal_<name>` tool for every command of its script language (SEND, WAITFOR,
    WAITIDLE, READSCREEN, STATUS).
  - WAITFOR waits on screen-change events, not sleeps, and matches the whole screen text, with
    a timeout.

## The design for sintranx

Owner rule (global): an MCP server is a TCP server on a fixed 127.0.0.1 port, inside the
program it belongs to, never stdio and never a separate program; many clients see the same live
state; calls run one at a time; UI changes go through the UI thread.

- **One MCP server inside sintranx**, on TCP port 5800 of 127.0.0.1 (owner, 2026-12-02).
  - It speaks MCP over HTTP (POST `/mcp`, one JSON-RPC message each), the form MCP clients
    connect to directly.
  - `--mcp-port N` takes another port, 0 any free one: for tests, which read the port from the log.
  - Start the program and the server is on; if the port is taken, sintranx says so and does
    not serve.
- **A thin Python client** `tools/sintranx_expect.py` over the MCP tools, with the calls of
  `nd100x_expect.py` (`expect`, `send`, `command`, `login`), so scripts written for nd100x
  move over easily. No sleeps in it: waiting is the server's job.
- **Tools:**

| Tool | Does |
|---|---|
| `terminal_open` / `terminal_close` / `terminal_list` | open, close, list terminals (by a stable id) |
| `terminal_send` | text and named keys (RETURN, the cursor keys) |
| `terminal_waitfor` | wait until text or a pattern is on the screen; timeout; returns the screen |
| `terminal_waitidle` | wait until the screen has not changed for N ms (counted, not slept); not built |
| `terminal_readscreen` | the 25 lines and the cursor |
| `terminal_output` | the bytes written to a terminal since a byte count, exactly as written, in hex (built; `tools/bak_compare.py` uses it) |
| `run` | type a command, wait for the prompt, return the output and how the program ended |
| `program_abort` | stop the program in a terminal |
| `tasks_list` | the task manager's list |
| `session_list` | the log-in sessions: number, user, kind, state, places taken |
| `login` / `lock` / `logout` | the log-in page and the start menu's rows; logout's `answer`: anyway or cancel |
| `quit` | end sintranx, at once |

## Missing pieces in sintranx

The console already gives a read that leaves the window's drawing alone and a wait for the
next change (`sx_console_read_grid`, `sx_console_wait_change`).

(none left for the first tool set)

## Tests it gives

ctest starts `SDL_VIDEO_DRIVER=dummy sintranx --root <folder>` and a Python test (on
`sintranx_expect.py`) connects to the port:
- opens a terminal and waits for `@`;
- runs a program and checks its output and how it ended;
- compares the screen with a saved text screen;
- calls `quit`.

No window and no sleeps; a failed wait prints the screen it saw. `--exit-after` stays as a
safety net.

