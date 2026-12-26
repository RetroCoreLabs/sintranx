# 1. Getting started

[Guide index](README.md)

## Start sintranx

```bash
make run                         # on SINTRANX_ROOT, else build/root; users SYSTEM and GUEST, no passwords
build/sintranx --root <folder>   # on another SINTRAN root folder
```

The root folder holds one folder per user and the user list `USERS.JSON`. `--user NAME` (and
`--password TEXT`) logs in at once without the log-in page.

To start without `--root`, name the root folder in the environment variable `SINTRANX_ROOT`, for
example in `~/.bashrc`:

```bash
export SINTRANX_ROOT=~/sintranx-root
make run                         # the first time: makes the folder and its USERS.JSON
build/sintranx                   # after that
```

| Started with | Root folder |
|---|---|
| `--root <folder>` | that folder, also when `SINTRANX_ROOT` is set |
| `SINTRANX_ROOT` set, no `--root` | the folder it names |
| neither | none: sintranx stops and says that one of the two must be given |

An empty `SINTRANX_ROOT` counts as not set. sintranx does not make `USERS.JSON` itself; without it
nobody can log in. `make clean` removes `build/`, and `build/root` with it, so keep files you want to
save in a root outside `build/`.

## Log in

sintranx starts at the log-in page. Type the user name and the password; a user without a
password logs in with the password field empty.

![The log-in page: fields for user name and password, and the log-in button.](images/login-page.png)

After the log-in the desktop shows: a console window running the @ command line, and the
taskbar along the bottom with the Start button and one button per window.

![The desktop after logging in as SYSTEM: one console window, TERM 1, and the taskbar.](images/desktop.png)

Windows can be moved, overlap, be minimised to the taskbar, maximised (the text grows) and
closed. A double click on a title bar sets the window back to its first size. A terminal
window is made larger or smaller by dragging its right or bottom border or that corner: it stays
80 x 25 characters and the text grows or shrinks with the window (no smaller than half size).

## The start menu

The Start button opens the start menu: New terminal, File browser, Text editor, Window demo,
Drawing demo, Task manager, Services and Users (SYSTEM only), Keyboard, Keyboard keys, Key list, SINTRAN
help, Change password, Lock, Logout, Shutdown. (A picture of the open menu is planned: it needs an MCP tool
that opens the menu, see the plan.)

## Lock

Lock shows the log-in page again while your programs keep running. Another user can log in beside
you; you get your desktop back by logging in again. The page names the users whose session is
locked.

![The log-in page after Lock: SYSTEM's session is locked and its programs run on.](images/lock-page.png)

## Change password

"Change password" in the start menu asks for the old password and the new one twice. The
password is kept in the root's `USERS.JSON`.

![The change-password page: old, new and again fields, Change and Cancel buttons.](images/change-password.png)

## Log out and shut down

Logout asks the programs of your session to close, then ends them; if some do not end, it asks
whether to log out anyway. Shutdown ends all of sintranx in order and is only for the users of
the group ADMIN (SYSTEM, plus the users named in `(SYSTEM)GROUPS:SXGR` as `ADMIN=SYSTEM,NAME`).
Typing LOGOUT at the @ prompt logs the desktop session out the same way.
