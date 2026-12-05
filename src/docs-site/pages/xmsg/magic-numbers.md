<!-- nav: 3 -->
# Ports and magic numbers

## A port inside its program

XFOPN gives the program a **port number**. Inside the program that number is enough: XFRCV,
XFCLS and XFSND name their own port by it. On lane 2 a fresh boot gave ports 7, then 10B (nd-lang
probe MONXC; the [XMSG plan](../sintranx/docs/plan-xmsg.md) section 2).

## A port seen from outside: the magic number

Another program addresses a port by its **magic number**, 32 bits in A and D:

| Register | Holds | Source |
|---|---|---|
| A | the **system number** of the machine | XFP2M on lane 2 gave A 144B (100), lane 2's system number |
| D | **port << 7**, OR a **random part** of 7 bits, 1 to 126 | XMSG kernel L03 `ZCRMG` 131055B (NDInsight `SINTRAN/XMSG/DOC/XMSG-MAGIC-NUMBER-LAYOUT-CARVED-2026-07-26.md`) |

XFP2M turns a port number into its magic number. The random part makes an old magic number of a
closed port useless when the same port number is opened again.

### The random part

The random part comes from ZRAND (XMSG kernel L03 131152B), a generator whose low seven bits step as
(53 r + 25) mod 128. Whenever its seed is 0, ZRAND loads it from SINTRAN cell 004137B, ATIM2: the low
word of the 20 ms clock counted since the system start. Two ports opened one after the other got
071B then 146B on one boot (nd-lang probes MONXF, MONXG; ndmonlib 200B YAML, verified claims).

### The system number in sintranx: 900

sintranx is its own machine, so it has its own system number: the named setting `system_number` in
`SINTRANX/settings/XMSG.json` in the SINTRAN root, made with **900** when it is missing (owner decision
2026-12-05). The core gives it to ndmonlib (`mon_xmsg_system_set_number`) before XMSG starts. A value
outside 1 to 65535 is refused, and XFP2M then stops by name. Lane 2 is system 100.

## The hashed magic number: the sender in 16 bits

When XFRCV hands over a message it gives the **sender** in A - not all 32 bits, but a 16-bit hash:

    A = (system number << 11) XOR (the low word of the sender's magic number)      (16 bits)

Carved from the XMSG kernel L03, inside MFRCV: 126217B `LDD 140,B`, 126220B `SHA ZIN 13`,
126221B `REXO SD DA`. It matches every lane-2 value: 021666B for the low word 001666B (probe MONXA K).
With system 100, 100 << 11 is 020000B; with 900 it is 020000B too in 16 bits. Only system 100 was
measured on lane 2.

!!! note "Not the same in RetroIO"
    RetroIO's C# kernel gives the low word alone and says so in its code ("an implementation choice
    of this kernel, not a claim about what SINTRAN computes"). See [Alignment](alignment.md).

To learn the full magic number of a sender (to answer it), a program reads the message status with
XFMST - the XMP library's routine XMPFMST does this in XECHO and XPING.

## Sources

- ndmonlib `metadata/calls/200B_XMSGFunction.yaml`, verified claims - shown in full in the
  [API reference](api-200B.md).
- sintranx commit 25cd6f8 (the system number setting).
- [XMSG plan](../sintranx/docs/plan-xmsg.md) sections 1 and 2.
