# sintranx

**sintranx** is a modern SINTRAN III - the operating system of Norsk Data's ND-100 and ND-500
computers - as one desktop program, written in C with SDL3. It opens windows with SINTRAN terminals,
runs real ND-100 programs on the nd100x emulator and ND-500 programs on nd500x, and answers every
monitor call those programs make through ndmonlib, a shared C library. The source is on GitHub:
[RetroCoreLabs/sintranx](https://github.com/RetroCoreLabs/sintranx). Licence: GPL-2.0-only.

## Start here

<div class="grid cards" markdown>

- **[What XMSG is](xmsg/index.md)** - SINTRAN III's message system, in plain words.
- **[Architecture](xmsg/architecture.md)** - the doors, the XMSG core on the kernel thread, XROUT,
  and where the network will attach.
- **[How messages flow](xmsg/flows.md)** - one message from start to end, ping and echo, the chat
  client starting up.
- **[API reference](xmsg/api-200B.md)** - every MON 200B function, generated from ndmonlib.
- **[Alignment](xmsg/alignment.md)** - sintranx against RetroIO's C# XMSG and the NDInsight
  spec, function by function.
- **[sintranx overview](sintranx/index.md)** - the desktop, the kernel thread, the shell, MCP and
  how programs run.

</div>

## How sure is each statement?

Every answer sintranx gives to a program is first **measured on lane 2**: the real SINTRAN III
VSX/500 L with XMSG, running on the nd100x emulator. What has not been measured is not guessed:
the program is stopped with a message that names the call. These pages follow the same rule - each
fact names its source, and what is not built is marked so.
