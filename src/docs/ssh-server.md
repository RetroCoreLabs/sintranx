# The ssh server

sintranx can be reached with any ssh client: `ssh USER@host -p 2222` gives a SINTRAN terminal of its
own in the running sintranx. The server is part of sintranx (`src/net`) and its first service
(`src/services`): started at boot when asked for, else off; SYSTEM stops and starts it while sintranx
runs (the start menu's "Services" tool, SYSTEM only, or the MCP tools service_list, service_stop,
service_start, service_set_mode and service_depends). A stop with users connected first shows SYSTEM who they are (Stop / Cancel); then each
gets the line "The ssh server is stopping.", his program is ended and his line ends as at LOGOUT. A
start by hand reads the setting below again (ON is not looked at), unless the command line gave the
server's place.

## Start it and reach it

```
build/sintranx --root <root> --ssh                          port 2222, this machine only
build/sintranx --root <root> --ssh --ssh-port 2022          another port
build/sintranx --root <root> --ssh --ssh-address 0.0.0.0    reachable from the network
ssh SYSTEM@localhost -p 2222
```

`--ssh` is a shorthand for `--start-service=SSH` (see "Starting services from the command line" in
`plan-rt-services.md`); `--ssh-port` and `--ssh-address` switch it on too. The log says where it listens and the host key's
fingerprint; the client shows the same fingerprint at the first connection. When the port is taken
the log says so and there is no ssh server: no other port is tried.

Or as a setting, read once at the start when no ssh option is given: the SINTRAN file
`(SYSTEM)SSH:SXCF`, on the host `SYSTEM/SSH.SXCF` in the root:

```
ON=YES
PORT=2222
ADDRESS=127.0.0.1
```

The file is refused as a whole, with the reason in the log, for a line it cannot have, and when a
user other than SYSTEM may write, append to or delete it.

Whether it starts at boot is kept in its service record `SINTRANX/services/SSH.SRVC` in the SINTRAN
root, beside `USERS.JSON` (src/services/service_file.h), not in `ON=`. At the first start without that file it is made from `ON=`: `START=BOOT` for `ON=YES`,
else `START=MANUAL`; from then on `ON=` is not read for the boot, and the Services tool or the MCP tool
service_set_mode changes `START=` (Automatic, Manual, Disabled). `PORT=` and `ADDRESS=` are still read
at every start. `--ssh` (or `--start-service=SSH`) and the other options start it at that boot without
changing the record. A record that says `DISABLED` refuses even then: the log says
`--start-service=SSH: refused: service SSH is disabled` and the server does not start. MANUAL and BOOT
records can be started this way.

On WSL a client on Windows reaches it at localhost too (a connection was tried). Another machine on the
network reaches it only when Windows hands the port on. Not tried here: `netsh interface portproxy
add v4tov4 listenport=2222 listenaddress=0.0.0.0 connectport=2222 connectaddress=<WSL's address>`
as administrator, sintranx started with --ssh-address 0.0.0.0, and a rule in the Windows firewall for the port. sintranx changes neither.

## What a log-in is

- The password is checked by sintranx's own user list. A log-in session of kind ssh is made; the
  desktop's Logout and Lock do not touch it. Its terminal and programs have their lines in the
  task list, with the session.
- The terminal runs the same shell as a window, with ND-100 and ND-500 programs, and has a terminal
  number of its own, as every window, so a scratch file of its own. Programs that open windows (MON 175B)
  are refused by name.
- The terminal type is 6 (VT100) for the xterm family and 0 for others.
- ESCAPE is the ESC key. `LOGOUT` ends the connection, with SINTRAN's log-out text. A line that drops
  ends the program running and gives back what the session holds (`mon_session_end`); what was typed
  ahead is not carried out.
- At a shutdown of sintranx the client gets the line "sintranx is shutting down.", its program is ended
  and the line ends as at LOGOUT.

## Security

| Subject | What is done |
|---|---|
| Host key | Ed25519, made at the first start in `$XDG_CONFIG_HOME/sintranx` (else `~/.config/sintranx`), mode 0600; one that others may read is refused |
| Key exchange | ML-KEM 768 with X25519, sntrup761 with X25519, Curve25519 |
| Ciphers, MACs | ChaCha20-Poly1305, AES-256-GCM, AES-128-GCM; HMAC SHA-2 encrypt-then-MAC |
| Log-in | Password only. A user without a password, and one with only the 16-bit SINTRAN word, is refused; the log says why |
| What the client sees | The same refusal for a wrong name, a wrong password and a user without one |
| Guessing | A delay that grows to 10 s per address and per user; 3 tries a connection; 60 s to log in |
| Many connections | At most 4 not logged in from one address, 8 in all; 32 connections in all |
| Offered | One shell in a session. Not: commands, sftp, port, agent or X11 forwarding. No host shell is reachable |
| Log | Log-ins, refusals, ends, with address and user. No password, no unknown user name, no terminal text |
| Kernel thread | Never waits for a client: text waits in a buffer of 1 MiB. Over 64 KiB the program waits on its own thread before its next MON call; a full buffer hangs the line up |

## The libraries

libssh 0.12.2 (LGPL-2.1-or-later) on Mbed TLS 3.6.8 (Apache-2.0 or GPL-2.0-or-later; taken under the
GPL), both git submodules in `src/external`, pinned and built with sintranx (`src/cmake/ssh.cmake`).
`-DSX_SSH=OFF` builds without them. sintranx is GPL-2.0-only, which decides most of it:

| Library | Why, or why not |
|---|---|
| libssh | Has the server side, maintained, with the security fixes of 2026 ([0.12.2](https://www.libssh.org/?p=999)) |
| libssh with OpenSSL 3 | Apache-2.0 only: not compatible with GPL-2.0-only |
| Mbed TLS 3.6 | Long-term branch ([releases](https://github.com/Mbed-TLS/mbedtls/releases)), given support to March 2027 |
| libssh2 | Client side only |
| wolfSSH | GPL-3 |
| Dropbear | A program, not a library |

## Not there

- Public keys: passwords only.
- The size of the client's window is taken and not used. That is the windows' own limit: a terminal
  is 80 x 25 (`SX_CONSOLE_COLS`, `SX_CONSOLE_ROWS` in `app/console.h`), a larger window has a larger
  font (`TERM_BASE_W`, `TERM_BASE_H` in `app/main.c`), the shell's lists are laid out for 80
  columns (`COLS` in `shell/shell.c`), and a search of ndmonlib by name found no monitor call that tells a program a size (not proof): programs get it
  from the terminal type. A client's window needs 80 x 25 for programs that use the whole screen.
- National characters, the windows' own limit too. A typed character that is not ASCII gives no key
  (as `SDL_EVENT_TEXT_INPUT` in `app/main.c`), whole: no byte of its UTF-8 gets through. What a
  program writes is 7-bit, without its parity, so `[ \ ] { | }` show as such. The national
  variant per terminal (`window-call-design.md`) is not built for any terminal; when it is, it
  belongs in `app/console.c`'s text and in `net/xterm_keys.c`, for windows and lines alike.
- `WHO-IS-ON`, and other commands the shell does not have in a window either.
