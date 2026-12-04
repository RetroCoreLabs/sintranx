# Plan: the sintranx user guide

**Next:** the MCP tools in section 3 (mouse click and key presses for every window, a password
change, a file browser and text editor that can be driven), so the chapters marked "needs a tool"
get their pictures.

The guide lives in `src/docs/guide/` (index: `src/docs/guide/README.md`). Its pictures are in
`src/docs/guide/images/` and are never drawn by hand: `make docs-images` runs
`src/tools/docs_tour.py`, which starts sintranx with no window (SDL's dummy video driver and
software renderer), drives it through its own MCP server and writes each picture with the MCP
tool `screenshot`. The owner's desktop is never used.

Rule (also in `.github/CONTRIBUTING.md` and `src/docs/guide/README.md`): after a large change to
anything visible, the pictures are retaken with `make docs-images` in the same piece of work,
every PNG is looked at, and the pages are corrected to match.

Owner rule, 2026-12-04: **MCP must be able to control everything in sintranx.** Every thing the
desktop can do is also an MCP tool on the same live state. A screen the tour cannot reach over MCP
is listed below as "MCP tool needed: <name>" and in `src/docs/BUGS.md`; the tour does not work
around it (no pushed mouse events, no fixed pixel positions).

## 1. Chapters, simple to advanced

"Picture" names the file in `src/docs/guide/images/`; "Steps" are the MCP calls the tour makes.
State: **done** (page and picture exist), **needs a tool** (the feature exists, the tour cannot
reach the screen yet), **planned** (the feature itself is not built; the page says so and shows
nothing).

| # | Chapter | Picture(s) | Steps over MCP | State |
|---|---|---|---|---|
| 1 | Start and log in | `login-page.png`, `desktop.png` | start without `--user`; `screenshot`; `login SYSTEM`; `terminal_waitfor 1 @`; `screenshot` | done |
| 2 | The @ command line: commands | `terminal-commands.png` | `run 1 "CREATE-FILE NOTES:SYMB,0"`, `run 1 LIST-FILES`; `screenshot window="TERM 1"` | done |
| 3 | ND-500 programs (:DOM) | `nd500-program.png` | `run 1 TRAP2:DOM`; `screenshot` of TERM 1 | done |
| 4 | ND-100 programs (:PROG, :BPUN) | `nd100-program.png` | `terminal_open`; `terminal_send QED-1644L`; `terminal_waitfor QED`; `screenshot` | done when `src/local.mk` names the ND archive, else skipped by name |
| 5 | WebAssembly programs (.snx) | `snx-program.png` | `run 1 HELLO:SNX`; `screenshot` of TERM 1 | done |
| 6 | Programs with windows (MON 175B) | `window-call-program.png` | `terminal_open`; `terminal_send WINDOW:DOM`; `window_list` until it shows; `screenshot` | done |
| 7 | Several consoles | `multiple-consoles.png` | `terminal_open` twice; `run`; `screenshot` | done |
| 8 | Task manager | `task-manager.png` | `menu_open "Task manager"`; `screenshot window=` | done |
| 9 | File browser: look | `file-browser.png` | `menu_open "File browser"`; `screenshot` | done |
| 9b | File browser: change user, open a text file, start a program | - | MCP tool needed: `files_select`, `files_open` | needs a tool |
| 10 | Text editor: open | `text-editor.png` | `menu_open "Text editor"`; `screenshot` | done |
| 10b | Text editor: open a file, type, save | - | MCP tool needed: `editor_open`, `window_key`/`window_text`, `editor_save` | needs a tool |
| 11 | Demos with buttons, fields and drawing | `window-demo.png`, `drawing-demo.png` | `menu_open`; `screenshot window=` | done |
| 11b | Pressing a demo's button | - | MCP tool needed: `window_click` | needs a tool |
| 12 | Keyboard: ALT keys, key list | `keyboard-keys.png`, `key-list.png` | `menu_open`; `screenshot` | done |
| 13 | Copy and paste | - | MCP tool needed: `window_drag` (mark text), `clipboard_get`, `clipboard_paste` | needs a tool |
| 14 | Lock and log in again | `lock-page.png` | `lock`; `screenshot`; `login` | done |
| 15 | Log out | - | `logout` works; a picture of the question needs a program left running: tour step to add | needs a step |
| 16 | Change password | `change-password.png` | `menu_open "Change password"`; `screenshot` | picture done; MCP tool needed: `password_change` (fill and send the form, or cancel it) |
| 17 | User management (SYSTEM) | `users-tool.png` | `menu_open Users`; `screenshot` | picture done; MCP tool needed: `user_add`, `user_remove`, `user_set` |
| 18 | Services (SYSTEM) | `services-tool.png` | `menu_open Services`; `screenshot` | done (`service_*` tools exist) |
| 19 | ssh log-in | - | `service_start SSH`; a picture of an ssh client is not a sintranx window | text only, links `src/docs/ssh-server.md` |
| 20 | Shutdown | - | MCP `shutdown` exists; a picture of its question needs a program left running | needs a step |
| 21 | Scripting sintranx over MCP | - | text: the tool list, `src/tools/sintranx_mcp.py` | done (text) |
| 22 | Start menu open | - | MCP tool needed: `menu_show` (open the start menu so it is drawn) | needs a tool |
| 23 | Tektronix graphics, the TDV 2200 drawn keyboard | - | - | planned (`plan-tektronix.md`) |
| 24 | Virtual machines | - | - | planned (`plan-virtual-machines.md`) |

## 2. What the tour needs on this machine

- A built `build/sintranx` (`make`).
- Optional: `src/local.mk` with `ND_ARCHIVE` (and `ndtool` on PATH) for the ND-100 chapter, and
  `ND500_DOMS` for more :DOM files. Real Norsk Data files go only into the tour's temporary root,
  never into the repository. Missing, the tour prints which chapter it skipped.

## 3. MCP tools needed (owner rule: MCP controls everything)

Each also has a BUGS entry (S-number in `src/docs/BUGS.md`, "MCP tool needed").

- `window_click` - press a button or a field of any window (by window title and element name,
  not by pixel), so demos, the Users tool and the Services tool can be driven as a person does.
- `window_key` / `window_text` - type into the window in front (editor, dialogs, password page).
- `password_change` - send or cancel the change-password page.
- `files_select`, `files_open` - the file browser: choose a user, a file; open or start it.
- `editor_open`, `editor_save` - the text editor on a named file.
- `user_add`, `user_remove`, `user_set` - what the Users tool does.
- `keys_set` - what the Keyboard keys tool does (ALT key to TDV key).
- `clipboard_get`, `clipboard_paste`, `window_drag` - copy and paste.
- `menu_show` - the start menu open, so it can be pictured.

## 4. Pictures of the architecture

`src/docs/images/` holds the architecture pictures (made by another piece of work). They are
redrawn when the architecture changes (a new thread, subsystem, service or way in); the
`sintranx-docs` skill names this step.
