# 5. Administration

[Guide index](README.md)

The tools in this chapter are in the start menu of user SYSTEM only.

## Users

The Users tool looks after the users of the root (the list in `USERS.JSON` and their folders).

![The Users tool, opened by SYSTEM: the users SYSTEM, GUEST and DEMO, a name field and the Create, Delete and Give space buttons.](images/users-tool.png)

## Services

Services are the parts sintranx starts at boot or by hand - the ssh server is one. The Services
tool shows each one's state and start mode (automatic, manual, disabled) and starts and stops it.
Each service has its record `SINTRANX/services/NAME.SRVC`. A stop with users still connected
asks first; each user is told, their program ends and they are logged out.

![The Services tool: the SSH service, stopped, start mode manual.](images/services-tool.png)

### The COSMOS file server

The service `FASERV` (row "COSMOS file server") is the COSMOS file server `*FA-SERVER`: other
systems on the XMSG link read and write files in this sintranx's root through it, the files
opened as the user the client names. It is off at first: its record
`SINTRANX/services/FASERV.json` is made with start mode manual and no settings, and while it is
stopped nothing is named `*FA-SERVER`. (A service name is at most 7 letters and digits, so the
longer name COSMOS-FILE-SERVER cannot be one.)

To switch it on, as SYSTEM in the Services tool, give it two settings in its Settings field and
press Start (or set the start mode to automatic to start it at every boot):

```
token=90BB conversation=42
```

- `token` (hexadecimal, required): the word the server puts on its replies. Real servers were
  seen using 90BB (D102) and 9081 (D100); how a real server picks it is not known, so sintranx
  has no default.
- `conversation` (hexadecimal, required): the number of the first conversation; it counts
  up by one per conversation. Real servers' numbers were small (0004, 003F, 0042 to 0046).

When it runs, the row says `*FA-SERVER port XXXX`, and each open conversation shows as a user
of the service. A request the server cannot answer yet (a directory listing, for one) stops the
whole server; the log names the case.

## Initial commands

SINTRAN III carries out its initial commands (start-up commands) as SYSTEM when it starts.
sintranx keeps them in the host file `SINTRANX/initial-commands.txt` in the root, beside
`services/`: one command a line, written as `LIST-INITIAL-COMMANDS` prints them; empty lines are
skipped; at most 32 lines of under 120 characters. At boot sintranx reads the file, gives the
list to `LIST-INITIAL-COMMANDS`, and carries out each line in order as SYSTEM, in a session of
its own whose output is not shown. No file: no initial commands.

A line sintranx cannot carry out (today `ENTER-DIRECTORY` and `APPEND-BATCH`, and any command
that asks a question) is not done; the log names it and says why (BUGS S41), and sintranx goes
on with the next line. What real SINTRAN does when an initial command fails has not been
measured. Example, the lane-2 pack's list:

```
ENTER-DIRECTORY PACK-ONE DISC-75MB-1 0
SET-ERROR-DEVICE 1
BATCH
APPEND-BATCH 1 (SYSTEM)LOAD-MODE:BATC SYSTEM-OUTPUT-1
```

Here `SET-ERROR-DEVICE 1` and `BATCH` are carried out: batch process 1 starts and `WHO-IS-ON`
lists it as `670  SYSTEM`, as on lane 2.

## Log in over ssh

`--ssh` (or starting the SSH service) runs an ssh server inside sintranx, on 127.0.0.1:2222 unless
told otherwise. `ssh USER@127.0.0.1 -p 2222` gives a SINTRAN terminal with its own @ command line
and session. Everything about it: [../ssh-server.md](../ssh-server.md). (No picture: an ssh client
is not a sintranx window.)
