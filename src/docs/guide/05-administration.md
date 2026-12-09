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
