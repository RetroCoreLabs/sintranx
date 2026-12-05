# sintranx in brief

![sintranx - the whole system](docs/images/sintranx-system.svg)

| Part | What it is | Where |
|---|---|---|
| **Desktop** | one SDL3 window with SINTRAN terminals (TDV 2200, 80 x 25, or VT100), tool windows, a menu and task buttons | `src/app`, `src/desktop`, `src/apps` |
| **Kernel thread** | the one thread that runs every monitor call (`sx_kernel_call`); ndmonlib's records belong to it | `src/kernel`, `src/core` |
| **Shell** | the @ command line; command names come from ndmonlib's list, the commands ndmonlib carries out are run on the kernel thread | `src/shell`, `src/run` |
| **Programs** | ND-100 programs on nd100x, ND-500 programs on nd500x, `.snx` programs on libwasmvm, native tools - one way to start and stop each | `src/subsys` |
| **MCP** | an MCP server inside the app (127.0.0.1, port 5800 by default) that drives everything over the network: log in, run, open terminals, take screenshots | `src/mcp`, `src/tools/sintranx_mcp.py` |

## More pictures

- [How a monitor call travels](docs/images/sintranx-monitor-call.svg)
- [Files on the host disk](docs/images/sintranx-disk.svg)
- [What is planned](docs/images/sintranx-planned.svg)

## Read further

- [User guide](docs/guide/README.md) - getting started, the command line, programs, the desktop tools,
  administration, scripting.
- [OS design](docs/os-design.md) - why sintranx is one hardened process for every user.
- [XMSG plan](docs/plan-xmsg.md) - what is built and what is next in XMSG.
- [Plan](docs/PLAN.md) and [defects](docs/BUGS.md).
- Build and test: the [README on GitHub](https://github.com/RetroCoreLabs/sintranx#readme).
