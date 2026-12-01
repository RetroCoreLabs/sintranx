# Scripting sintranx from outside

Next: decide the port, then build the console pieces (items 2 and 3 under "Missing").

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

- **One MCP server inside sintranx**, on a fixed port.
  - It speaks JSON-RPC, one message per line, on the socket, and the HTTP `/mcp` form so Claude
    Code can connect as it does to RetroTerm.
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
| `terminal_waitidle` | wait until the screen has not changed for N ms (counted, not slept) |
| `terminal_readscreen` | the 25 lines and the cursor |
| `run` | type a command, wait for the prompt, return the output and how the program ended |
| `program_abort` | stop the program in a terminal |
| `tasks_list` | the task manager's list |
| `quit` | end sintranx |

## Missing pieces in sintranx

1. Opening and closing a terminal from the MCP thread: the window manager belongs to the UI
   thread, so the MCP thread asks the UI thread (`SDL_RunOnMainThread` or a user event) and
   waits for the answer.
2. The console's "changed" flag serves one reader: `sx_console_snapshot` clears it, so an MCP
   read would make the window miss a redraw. Add a change counter and a read that does not
   clear the flag.
3. Waiting for screen text: a condition the console signals on every change, and
   `sx_console_wait_change(console, counter, deadline)`; waitfor loops read, match, wait.
4. How a program ended, per session (normal end, MON stop and its text, aborted), for `run`.
5. A stable id per terminal and a terminal list the MCP thread can read safely.
6. `quit`: a flag the UI loop checks.

## Tests it gives

ctest starts `SDL_VIDEO_DRIVER=dummy sintranx --root <folder>` and a Python test (on
`sintranx_expect.py`) connects to the port:
- opens a terminal and waits for `@`;
- runs a program and checks its output and how it ended;
- compares the screen with a saved text screen;
- calls `quit`.

No window and no sleeps; a failed wait prints the screen it saw. `--exit-after` stays as a
safety net.

## Open

- The port number (RetroTerm has 5715; nd100x's gateway 5010/5020; COSMOS hub 5010).
