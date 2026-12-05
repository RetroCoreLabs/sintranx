<!-- nav: 1 -->
# What XMSG is

XMSG is how programs on a SINTRAN III machine send each other messages - on the same machine, or
on two machines joined by a line or a network. COSMOS, Norsk Data's networking (file transfer,
remote log-in, mail), is built on top of it.

## The idea in five words: port, buffer, write, send, receive

1. A program **opens a port** - a numbered mailbox that belongs to it.
2. It **takes a message buffer** from XMSG's own memory.
3. It **writes bytes** into the buffer.
4. It **sends** the buffer to another port. The buffer itself moves: nothing is copied.
5. The program that owns that port **receives** it, reads the bytes, and either gives the buffer
   back or sends it on - often straight back as the answer.

Every one of these steps is one call of a single monitor call, **MON 200B**. The function goes in
the T register (XFOPN open, XFGET take a buffer, XFWRI write, XFSND send, XFRCV receive, ...), the
parameters in A, D and X, and the answer comes back in T: above 0 done, 0 not finished yet, below 0
an error code.

![The life of one message](images/xmsg-message-life.svg)

## Addresses: magic numbers

Outside its own program a port is known by a 32-bit **magic number**: the machine's system number,
the port number and a small random part, so a stale address from a closed port is not taken for a
new one. See [Ports and magic numbers](magic-numbers.md).

## Names: XROUT

A program that only knows a **name** (`*TADADM`, `*CHAT`) sends a **letter** to **XROUT**, XMSG's
name and routing service, which is itself an XMSG program. XROUT forwards the letter to the port
that holds the name, or answers that nobody does. Servers give their ports names through XROUT.

## Where XMSG lives in sintranx

The XMSG tables (tasks, ports, messages) are part of ndmonlib, owned by sintranx's kernel thread, the
one thread that runs every monitor call. XROUT runs there too, as a task of its own. ND-100 programs
reach it through MON 200B; the ND-500 doors (MON 512B and 513B) and the .snx door are being built.
See [Architecture](architecture.md).

## Sources

- COSMOS Programmer Guide ND-60.164.3, appendices A and B (in the NDInsight repository,
  `Operations/Cosmos/`).
- SINTRAN III Communication Guide ND-60.134.2, sections 4.3 and 4.4 (NDInsight `Reference-Manuals/`).
- NDInsight `SINTRAN/XMSG/DOC/XMSG-API.md` and ND's own constants file `XMSG-VALUES-L.SYMB`.
- What sintranx does with each of them: [the XMSG plan](../sintranx/docs/plan-xmsg.md), section 1.
