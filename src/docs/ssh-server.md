# The ssh server

sintranx can be reached with any ssh client: `ssh USER@host -p <port>` gives a SINTRAN terminal of its
own in the running sintranx. The server is part of sintranx (`src/net`) and its first service
(`src/services`). It is OFF on a fresh root; SYSTEM switches it on, changes its port and address and
stops and starts it while sintranx runs (the start menu's "Services" tool, SYSTEM only, or the MCP
tools service_list, service_show, service_set_settings, service_set_comment, service_stop,
service_start, service_set_mode and service_depends). A stop with users connected first shows SYSTEM
who they are (Stop / Cancel); then each gets the line "The ssh server is stopping.", his program is
ended and his line ends as at LOGOUT.

## Its settings: the service record

Everything about the server is kept in one JSON file, `SINTRANX/services/SSH.json` in the SINTRAN
root, beside `USERS.JSON` (src/services/service_file.h). It is not in a SINTRAN user's folder, so no
SINTRAN program sees it. A fresh root gets:

```
{
  "name": "SSH",
  "program": "SINTRANX:SSH",
  "start": "manual",
  "after": [],
  "parameters": {
    "port": "22",
    "address": "127.0.0.1"
  },
  "comment": ""
}
```

- `start`: `boot` (starts when sintranx starts), `manual` (only by hand; the default, so the server
  is off on a fresh root) or `disabled` (never, also not from the command line).
- `parameters.port`: the port it listens on, 1 to 65535. The default is 22, the standard ssh port.
  On Linux a port below 1024 needs extra rights (root, or the program given CAP_NET_BIND_SERVICE);
  without them choose a port of 1024 or above, such as 2222.
- `parameters.address`: the host address it listens on; 127.0.0.1 (the default) is this machine
  only, 0.0.0.0 every network the machine is on.
- `comment`: free text for the people who run the machine.

Change them in the Services window (Settings: `port=2222 address=127.0.0.1`, then Set; `name=`
takes a parameter away; Comment: a line of text, then Set) or with the MCP tools
`service_set_settings` and `service_set_comment`. A running server keeps its port until it is
restarted; every start reads the record again. Only SYSTEM may change them.

When the port cannot be opened the start fails, nothing else is tried, and the Services window shows
the service as `failed`, with the reason in plain words in its note and in the log, for example
`FAILED: another program already uses port 22 on 127.0.0.1` or `FAILED: port 22 on 127.0.0.1 needs
extra rights: ...`.

Older roots: an old `SINTRANX/services/SSH.SRVC` or `(SYSTEM)SSH:SRVC` (KEY=VALUE lines) is read once
when sintranx starts and written again as `SSH.json`; the old file is then deleted.

## Start it and reach it

```
build/sintranx --root <root> --ssh                          the port and address saved in SSH.json
build/sintranx --root <root> --ssh --ssh-port 2222          another port, for this run
build/sintranx --root <root> --ssh --ssh-address 0.0.0.0    reachable from the network, for this run
ssh SYSTEM@localhost -p 2222
```

`--ssh` is a shorthand for `--start-service=SSH` (see "Starting services from the command line" in
`plan-rt-services.md`). Plain `--ssh` listens on the port and address saved in the record
(`parameters.port`, `parameters.address`; 22 and 127.0.0.1 when the record has none), the same as a
start from the Services window (owner, 2026-12-04). `--ssh-port` and `--ssh-address` switch it on
too, and each takes the place of the record's value for this run only, without changing the record:
`--ssh --ssh-port 2222` uses port 2222 and the record's address. A saved port that is not a port
fails the start with the reason, unless `--ssh-port` was given. The log says where it listens
and the host key's fingerprint; the client shows the same fingerprint at the first connection. A
record that says `disabled` refuses even then: the log says
`--start-service=SSH: refused: service SSH is disabled` and the server does not start.

The old setting file `(SYSTEM)SSH:SXCF` (on the host `SYSTEM/SSH.SXCF`; lines `ON=YES`, `PORT=`,
`ADDRESS=`) is read only once, when there is no `SSH.json` yet: `ON=YES` makes the new record
`start: boot`, and its `PORT` and `ADDRESS` become the record's parameters. After that it is not read.
The file is refused as a whole, with the reason in the log, for a line it cannot have, and when a
user other than SYSTEM may write, append to or delete it.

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
