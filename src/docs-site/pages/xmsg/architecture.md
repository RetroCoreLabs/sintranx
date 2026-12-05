<!-- nav: 2 -->
# Architecture

![XMSG in sintranx - who talks to whom](images/xmsg-architecture.svg)

## The four layers, top to bottom

### Programs

| Kind | Runs on | Example |
|---|---|---|
| ND-100 program (`:PROG`, `:BPUN`) | the nd100x CPU, one CPU for each run | NOTIS-DS-NO-D04, the real CHAT and CHAT-MON clients |
| ND-500 program (`:DOM`) | the nd500x CPU, one machine for each run | nd-lang's ND-500 chat builds |
| `.snx` program | libwasmvm (WebAssembly) inside sintranx | the PLANC chat built for .snx (planned) |
| Native tool | C inside sintranx (`src/subsys/native`) | - |

### Doors - how each kind makes an XMSG call

| Door | State | Source |
|---|---|---|
| **MON 200B**, ND-100: T = function and option bits, A D X parameters, status in T | **built** for the cases measured on lane 2; every other case stops the program by name | ndmonlib `src/handlers/mon_200B_XMSGFunction.c`; [API reference](api-200B.md) |
| **MON 512B / 513B**, ND-500: re-issue 200B for the program's shadow task on the ND-100 | **in work**: both stop by name today; to be routed to the same XMSG core (one implementation, two calling forms) | [XMSG plan](../sintranx/docs/plan-xmsg.md) section 5a, blocker C6 |
| **.snx call record**: one address, a record with the call number and its arguments | the door exists for monitor calls; XMSG through it is **not built** | [the .snx door analysis](../sintranx/docs/analysis-snx-door.md); XMSG plan section 6 step 4 |
| **Kernel-thread call** for native code | **planned** | XMSG plan section 7 |

### The kernel thread

sintranx has one **kernel thread**. Every monitor call of every program is handed to it
(`sx_kernel_call`) and runs there, one at a time, because ndmonlib's records - MonSystem,
MonSession, MonProgram - belong to that one thread. The XMSG tables are part of MonSystem.

A call that has to wait - XFRCV with the wait option XFWTF and nothing queued - must not hold the
kernel thread. The call returns on the kernel thread, the **program's own thread** waits, and the
kernel wakes it when a message is queued on a port; then the call is made again (built in ndmonlib,
XMSG plan section 7).

Inside the kernel thread:

- **The XMSG core** (ndmonlib `src/support/mon_xmsg.c`): tasks, up to 128 ports, up to 256 message
  buffers, the largest message 2500 bytes (`include/ndmon/mon_xmsg.h`, the VSX L defaults). A program's
  XMSG task is disconnected when the program is back at the @ prompt, as SINTRAN III does.
- **XROUT** (ndmonlib `src/support/mon_xrout.c`), the name and routing service, as a task of its own
  reached only by letters. Built: a letter (XSLET) to a name nobody holds is answered "unknown name"
  (XRUNN), as lane 2 answers. Not built: XSNAM, giving a port a name, so its name table is empty.
- **Magic numbers** with the system number 900 from sintranx's setting - see
  [Ports and magic numbers](magic-numbers.md).

### Network

Nothing between machines is built in sintranx yet: one machine first, then ndmonlib's network layer
(XMSG plan section 6, steps 5 and 6). RetroIO's C# XMSG and the real ND links are described in
[Network - HDLC and Ethernet](network.md).

## Where to read the code

| What | File |
|---|---|
| The kernel thread | `src/kernel/` in this repository |
| Starting XMSG at the core start, the system number setting | `src/core/` |
| Disconnecting a program's XMSG task at the @ prompt | `src/run/run.c` |
| The 200B door | ndmonlib `src/handlers/mon_200B_XMSGFunction.c` |
| The XMSG core and XROUT | ndmonlib `src/support/mon_xmsg.c`, `src/support/mon_xrout.c` |
