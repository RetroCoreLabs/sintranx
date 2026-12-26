# 6. Scripting over MCP

[Guide index](README.md)

An MCP server runs inside sintranx, on 127.0.0.1:5800 (`--mcp-port N` for another port, 0 for
any free one). It speaks MCP over HTTP: a POST to `/mcp` carries one JSON-RPC message. Many
clients can be connected at once, and they all see the same live desktop.

The tools, by group:

| Group | Tools |
|---|---|
| Consoles | `terminal_list`, `terminal_open`, `terminal_close`, `terminal_readscreen`, `terminal_send` (text, paste, `bytes` as numbers 0-255 and named keys; a byte 0 goes in `bytes` or as the key NUL, and a `\u0000` in text or paste is refused, since the text would end there), `terminal_waitfor`, `terminal_settle` (waits until the screen has had no change for a quiet time), `terminal_output`, `terminal_read_new` (all text written since this client's previous call, also what rolled off the screen; each MCP client has its own place, by the Mcp-Session-Id header the answer to initialize gives; the terminal keeps the last 65536 bytes, and the answer says how many bytes were dropped when more was written), `terminal_keywait` ("waiting" while a program on the terminal waits for a key, else "not waiting"; for typing the next line when the program reads, not on a timer), `run` |
| Desktop | `menu_open`, `menu_show` (opens the start menu and lists its rows with their click points), `window_list`, `windows`, `window_place`, `window_raise`, `window_close`, `window_type`, `window_click`, `window_scroll`, `window_drag` (press, move, release in desktop pixels: a border drag sizes a window, a title bar drag moves it), `window_read` (a list's line also says its first row shown and a row's height: `top 0 row_h 22`), `screenshot`, `tasks_list`, `quit` |
| A person's steps | each clicks and types on the live window as a person does, opening the tool from the start menu when it is not shown: `password_change` (the change-password page: old, new, again, or cancel), `files_select` and `files_open` (a click or a double click on a file in the file browser), `editor_open` and `editor_save` (the text editor's File menu and its dialogs), `user_add`, `user_remove` (asks first; answer delete or cancel) and `user_set` (Give space) in the Users tool, `keys_set` (a key and what it sends in the Keyboard keys tool), `clipboard_get`, `clipboard_paste` (Ctrl+Shift+V in a terminal, Ctrl+V in a program's window) |
| Sessions | `session_list`, `login`, `lock`, `logout`, `shutdown` |
| Services | `service_list`, `service_start`, `service_stop`, `service_set_mode`, `service_depends` |
| SINTRAN help | `help_search` (a query: names, short forms, words of the descriptions; one line a command with its mark), `help_show` (a command's description; a short form is taken, an unknown or ambiguous name is an error) |

`src/tools/sintranx_mcp.py` is a small Python client:

```python
from sintranx_mcp import Sintranx
sx = Sintranx()                       # 127.0.0.1:5800
sx.waitfor(1, "@")
sx.send(1, "LIST-FILES\r")
sx.menu_open("Task manager")
sx.screenshot("/tmp/desktop.png")     # the desktop as drawn, as a PNG
```

`make docs-images` uses exactly this to take the pictures of this guide. Running sintranx with
no display: `SDL_VIDEO_DRIVER=dummy SDL_RENDER_DRIVER=software build/sintranx --root <folder>`.

Every thing the desktop can do is meant to be an MCP tool as well; the ones still missing are
listed in [../plan-user-guide.md](../plan-user-guide.md).
