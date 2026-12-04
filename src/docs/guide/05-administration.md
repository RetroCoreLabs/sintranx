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

## Log in over ssh

`--ssh` (or starting the SSH service) runs an ssh server inside sintranx, on 127.0.0.1:2222 unless
told otherwise. `ssh USER@127.0.0.1 -p 2222` gives a SINTRAN terminal with its own @ command line
and session. Everything about it: [../ssh-server.md](../ssh-server.md). (No picture: an ssh client
is not a sintranx window.)
