# sintranx release

One program file per host, with everything built in (SDL3 and, on Windows, the MinGW runtime):

| File | Host |
|---|---|
| `sintranx-windows-x64.exe` | Windows 10 or 11, x64 |
| `sintranx-linux-x64` | Linux x64 (X11 or Wayland), built on Ubuntu 22.04 |
| `sintranx-macos-arm64` | macOS on Apple silicon |

## What it needs besides the program

- **A SINTRAN root folder**: the host folder that holds the users' files. Make an empty folder and
  put a file `USERS.JSON` in it with the two users SYSTEM and GUEST, no passwords:

  ```json
  {"users": [{"name": "SYSTEM", "directory_index": 0, "user_index": 0},
             {"name": "GUEST", "directory_index": 0, "user_index": 9}]}
  ```

  Then start it on that folder: `sintranx-windows-x64.exe --root <folder>` (on Linux and macOS
  `chmod +x` the file first). It starts at the log-in page; log in as SYSTEM or GUEST with the
  password field empty. Instead of `--root`, the folder can be named in the environment variable
  `SINTRANX_ROOT`; with neither, sintranx stops and says so.
- **ND programs are not included.** The :PROG, :BPUN and :DOM programs sintranx runs (the real
  SINTRAN III compilers and tools) are Norsk Data files and cannot be shipped. Copy your own into
  the root folder's user folders. The shell and the commands sintranx carries out itself work
  without them.

## Not in every build

- **Windows: no ssh server.** `--ssh` answers that this sintranx was built without the ssh server
  (BUGS.md S90).
- **macOS:** the program is not signed. The first start needs a right click on the file, Open.
