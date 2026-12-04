# Virtual ND machines inside sintranx (LATER phase)

Next: the VM engine (requests E1-E5, questions Q1-Q3). Built early, at the owner's word
(2026-12-04): the VM manager window and the definition file, with no engine behind them (see
"What is built").

## What the owner asked for (2026-12-01)

- sintranx can boot "virtual" ND machines, each running the full real SINTRAN III from a disk
  image, inside sintranx.
- Each VM's console is its own desktop window, marked as special. Closing it warns that the VM
  will shut down.
- Each VM has its own CPU and its own CPU number.
- A sintranx application, the VM manager, defines VMs: settings, disk images, devices (drivers).
- Every XMSG adapter plugs into a "virtual cable". The other end is another VM inside sintranx,
  or TCP, or a real serial port.
- A VM's ethernet can be mapped to a host network adapter.
- Borrow ideas from Hyper-V.

This is not the sintranx shell. The shell runs ONE program at a time in nd100x or nd500x on the
shared sintranx core (ndmonlib). A VM runs a whole SINTRAN III of its own, with its own disks.
Nothing inside a VM uses ndmonlib.

## What exists today (measured by reading the code, 2026-12-01)

### Defining a machine
- nd100x reads an INI file: `[machine]` (cpu, mms, fpp, rtc), `[controller.<type>.<n>]` with
  `diskN = file`, `[controller.hdlc.N]` (mode server/client, host, port), `[terminals]`,
  `[boot] device = smd.0.0`, `[nd5000.N] station = 070B`. Examples are in nd100x `config/*.ini`.
- Devices: floppy, SMD, Winchester, SCSI disc and tape, CDC, drum, HDLC (up to 4 lines),
  Ethernet II, terminals, line printer, paper tape, RTC, panel, octobus, and the MF-bus link to
  the ND-500/ND-5000. All of these exist in nd100x `src/devices/`.

### One machine per process
nd100x keeps the whole machine in globals: the CPU registers (`g_reg`), memory, page tables, the
device manager, mounted drives, the ND-500 link (about 30 static variables), the CPU-number PROM,
the logger, the telnet server and the debugger. A page fault jumps out through ONE static
`setjmp` buffer, and signal handlers cover the whole process. nd500x is partly per-thread already
but still has a global trap state and a global CPU lock.

The ethernet card runs a 68000 emulator (Musashi) whose CPU is global, so there can be only
ONE ethernet card per process.

### CPU number
- On the ND-100 side, the VERSN instruction (ND-110 models) reads a 16-byte PROM. Its bytes 0-1
  are the number SINTRAN prints as "CPU NUMBER" (nd100x `src/cpu/cpu_instr.c` 255-280). It
  defaults to 102 and can be set only with the environment variable `ND100X_CPU_NUMBER`. There is
  no INI key, and the value is one per process.
- On the ND-5000 side there are bus station numbers (070B-076B) and CPU slot numbers. These are
  not a system number.
- The XMSG/COSMOS node number is set inside the SINTRAN image, not by the emulator (not verified).

### Console
Each terminal is a device with an output callback and a key-input call
(`terminal_queue_key_code`). A VM console window can hook these two. Whether the key input can be
called from another thread is not verified.

### HDLC (XMSG) lines
Raw HDLC frames on a byte stream: flag 7E, byte stuffing, FCS. Each line is a TCP server (one
peer), a TCP client (redials with backoff) or a real serial port. While the line is down, frames
the ND sends are dropped. RetroIO (C#) has the same split already: `ILinkTransport` (TCP, serial)
under `CodecLink` (HDLC or SLIP framing).

### Ethernet
Backends: TAP (Linux), Npcap (Windows), UDP multicast, RETH over TCP (a 2-byte length then the
frame), and the browser gateway. The COSMOS hub in RetroServer (TCP 5010) is a RETH hub.
Bridging TAP to a real adapter on Linux is described but not tested.

## The design

### 1. A VM is a machine object, not a process (the goal), with a process as the first step

Owner rule: sintranx is ONE hardened process. Several full machines in one process means nd100x
and nd500x must hold every machine's state in one struct per machine, instead of in globals. Per
area, how big that change is:

| Area | Size of the change |
|---|---|
| CPU registers, memory, page tables, the fault jump | large: every register access goes through `g_reg` |
| Device manager, mounted drives | medium: devices are already one object per card |
| ND-500 link (MF-bus bridge) | large: about 5,300 lines with static state |
| Ethernet card (68000 emulator) | large: Musashi is global by design |
| Config, logger, telnet | small to medium |
| Debugger | medium; it can stay one per process and attach to one VM |
| Signal handlers | they move out of the emulator into sintranx |

That work happens in nd100x and nd500x, done by the nd-lang session (owner rule). It is a
question for the owner whether a first version may run each VM as a child process of sintranx,
with the console over a pipe, before that work is done. That is a second process, so it goes
against "one process" and is NOT assumed here (open question Q1).

### 2. The VM definition: one text file per VM

Hyper-V stores settings in a binary file and VirtualBox in an undocumented XML file. We use one
readable text file per VM, kept in the VM's folder next to its disk images, plus a list of the
VMs sintranx knows about. The VM folder is what is exported and imported. On import, sintranx
asks the user to fix anything that does not fit the new machine, such as a missing serial port
or switch (Hyper-V does the same).

Settings, taken from what an nd100x INI holds plus the Hyper-V ideas that fit:
- name; machine kind (ND-100 model, with or without ND-500/ND-5000 CPUs);
- CPU number (the VERSN PROM value; also an INI key in nd100x, see request E1);
- memory size; MMS, FPP, RTC;
- disk controllers and the image on each unit; boot device;
- terminals (the first one is the console);
- HDLC lines 0..3, each plugged into a cable (section 4);
- ethernet card plugged into a switch (section 5);
- printer, paper tape;
- automatic start (start with sintranx, or not) and automatic stop (what happens when
  sintranx quits);
- checkpoints: a copy of the disk images taken before risky work (later).

Not copied from Hyper-V: hardware generations, fast virtual network cards, live migration,
dynamic memory, NUMA. An ND machine has one fixed hardware model, and SINTRAN needs the real
emulated cards.

### 3. The VM console window

- A new window kind, `VM console`. Its title bar has its own colour and the VM's name and CPU
  number, so it is never mistaken for a sintranx terminal.
- It is 80 x 25 like every TDV console window, and changes size only through the font (owner
  rule).
- Closing it asks:
  1. Stop SINTRAN cleanly. An ND machine has no power-button signal, so how SINTRAN is stopped
     from outside must be found first (open question Q2).
  2. Save the machine's state to a file (only if that gets built).
  3. Power off now (data on the disk images may be lost).
  4. Cancel (the default button).
- Whether a VM may keep running with its window closed is the owner's choice (open question Q3).
  VMware allows this; the owner's words say closing means the VM shuts down.
- The VM's other terminals can be opened as more windows from the VM manager.

### 4. Virtual cables for HDLC/XMSG lines

An HDLC line has exactly two ends, so its model is a cable, not a switch. Each line of a VM is
set to one of:
- not connected (the card exists, no cable);
- another VM's line, inside sintranx: two queues crossed over, no sockets;
- TCP client to host:port, redialling when the line drops (nd100x already does this);
- TCP server on a port, one peer;
- a real serial port (for example the HDLCGW board).

The list is VirtualBox's serial-port modes plus "another VM". The rules that come from what real
ND machines do:
- A cable never removes, merges, reorders or invents a frame. Real ND machines resend
  everything; treating a resent frame as new has caused four separate defects before.
- An in-process cable keeps the line speed the card is paced at (the HDLC card counts CPU
  ticks per byte) and needs a bounded queue with back-pressure, because two VMs can run at
  different speeds. What line speed SINTRAN expects has not been measured.

### 5. Virtual switches for ethernet (the Hyper-V model)

Ethernet is shared by many machines, so its model is a switch with ports. Named switches, as
in Hyper-V:
- **Private**: only VMs inside sintranx can see each other.
- **Internal**: VMs and the host computer (through a TAP device on Linux, or a loopback adapter
  with Npcap on Windows).
- **External**: bridged to a real network adapter of the host (TAP plus a Linux bridge, or
  Npcap on Windows).
- **Uplink**: the switch joins a RETH hub over TCP (RetroServer's COSMOS hub on 5010) or UDP
  multicast.

A VM's ethernet card plugs into one switch and can be moved to another. The switch repeats each
frame to every port except the one it came from, as RetroIO's `HubServer` does today.

Two limits stand in the way: only one ethernet card per process (the 68000 emulator), and
host-side mapping needs rights (creating a TAP needs root on Linux; Npcap needs administrator on
Windows).

### 6. The VM manager application

A sintranx window, opened from the start menu:
- a list of VMs with their state (off, running, paused);
- start, stop, power off, open console;
- a settings dialog with the hardware list on the left (CPU and memory, disks, terminals, HDLC
  lines, ethernet, printer) and the selected item's settings on the right;
- a switch editor (create Private / Internal / External / Uplink switches);
- import and export of a VM folder.

The task manager lists each running VM as a group with its CPU number, and a VM's own SINTRAN
programs are NOT listed there: they live inside the VM, out of sintranx's sight.

## What is built (2026-12-04): the VM manager window and the definition file, no engine

The owner, 2026-12-04: "we should early make the vm manager window so we can start play around with
ui and config even if the vm engine is not in place."

Built:
- **The definition file**, one JSON file a machine: `SINTRANX/vms/NAME.json` in the SINTRAN
  root, beside `SINTRANX/services` (a host folder, not a SINTRAN user's folder: no SINTRAN program
  sees it). The owner, 2026-12-04: one shared folder, and structured files, JSON. Read with cJSON
  from ndmonlib's submodule (the copy the MCP server uses), written by `vm/vm_file.c` in one fixed
  layout; a bad file is refused whole, with where in it and what is wrong. Reference below.
- **The VM manager's actions** (`vm/vm_manager.c`, `sx_vm_act`): list, show, create, edit
  (another NAME renames), delete (the disk images stay), start, stop. SYSTEM only.
- **The window** "Virtual machines" (`apps/vm_tool.c`), a start menu row for SYSTEM only, as Users
  and Services. A list of the machines (name, kind, state, CPU number, memory), a form with one
  field for each field of the file, the buttons New, Edit (or a double press on a row), Save,
  Delete (asks first, in the system's question box), Start and Stop, and a "Console and terminals"
  area that lists the chosen machine's console, terminal lines, HDLC cables and ethernet switch.
- **MCP tools** `vm_list`, `vm_show`, `vm_create`, `vm_edit`, `vm_delete`, `vm_start`, `vm_stop`,
  as the desktop's user. They call `sx_vm_act`, the same call the window makes.
- Tests: suite `vm` (`tests/test_vm.c`: the file, the refusals, the form, the files, the actions,
  the window's helpers, the MCP tools) and `vm_app` (`tests/test_vm_app.py`: the real program
  through MCP, the window opened from the start menu and pictured).

Not built:
- **The VM engine.** Start and Stop, in the window and over MCP, answer
  "VM engine not built yet (plan-virtual-machines.md)" and change nothing. Every machine is listed
  as "off", which is true: no machine can run. There is no simulated running state.
- The console window kind, the virtual cables and switches, the serial port server, import and
  export, the switch editor, checkpoints. The cable and switch names in a file are only checked for
  their form; nothing makes the cable or switch.
- One shared folder `SINTRANX/vms` (owner, 2026-12-04), not a folder per VM next to its disk
  images (section 2); a relative image path is taken from `SINTRANX/vms`.

### The definition file reference

One JSON object a machine, in `SINTRANX/vms/NAME.json`, at most 8192 bytes of ASCII. Words
(kind, type, cable, start, stop) are taken in any case and written in capitals. Written back
with two-space indents, members in this order, members not set left out:

| Member | Required | JSON type and value | Missing means |
|---|---|---|---|
| `name` | yes | string, 1 to 16 letters, digits or `-`; the file is `NAME.json` and must say the same name | - |
| `kind` | yes | string: `SINTRAN-ND100` (SINTRAN III on nd100x), `SINTRAN-ND100-ND500` (with an ND-500 on nd500x), `NDIX-ND500` (NDIX on nd500x) | - |
| `cpu_number` | no | whole number 0..65535: what SINTRAN prints as CPU NUMBER (section "CPU number") | not set |
| `memory_kw` | no | whole number of K words (1024 16-bit words), 1..65536; the range is the file's own limit, not a measured hardware limit | not set |
| `disks` | no | array, at most 8, of `{ "unit", "image" }`: unit `CONTROLLER.N.N` as nd100x names a boot device (`SMD.0.0`), no unit twice; image relative to `SINTRANX/vms` unless it starts with `/` | no disks |
| `boot` | no | string: the unit of one of the disks | not set |
| `terminals` | no | array, at most 16, of `{ "line": 0..63, "type": "TDV2200" or "VT100" }`, no line twice; the first is the console | no terminals |
| `hdlc` | no | array, at most 4, of `{ "line": 0..3, "cable", ... }`, no line twice. cable `NONE`; `VM` with `machine` (a machine name) and `machine_line` (0..3); `TCP-CLIENT` with `host` and `port` (1..65535); `TCP-SERVER` with `port`; `SERIAL` with `device` (section 4) | no HDLC lines |
| `ethernet` | no | array, at most 4 (the file's own limit), of `{ "switch": NAME }` (section 5) | no ethernet card |
| `start` | no | `MANUAL`, or `AUTOMATIC` (started with sintranx) | MANUAL |
| `stop` | no | `ASK` or `POWER-OFF`: what happens to a running machine when sintranx quits (open: question Q2) | ASK |
| `comment` | no | string, at most 120 characters | none |

A member not in this table, one given twice, a value of the wrong JSON type or out of range, or a
file that is not one JSON object refuses the whole file. The reason says where and what:
`kind: a bad value "VAX"`, `colour: not a member of a machine`, `hdlc[1].port: not a whole number
from 1 to 65535`, `disks[1].unit: the unit twice "SMD.0.0"`, `terminals[0].type is missing`,
`boot: "SMD.0.1" is not the unit of one of the disks`, `not JSON: it goes wrong near byte 17`.
Loading a file puts its name in front: `LAB1.json is refused: ...`.

Example:

```json
{
  "name": "LAB1",
  "kind": "SINTRAN-ND100",
  "cpu_number": 102,
  "memory_kw": 1024,
  "disks": [
    { "unit": "SMD.0.0", "image": "lab1-smd0.img" }
  ],
  "boot": "SMD.0.0",
  "terminals": [
    { "line": 0, "type": "TDV2200" },
    { "line": 1, "type": "VT100" }
  ],
  "hdlc": [
    { "line": 0, "cable": "VM", "machine": "LAB2", "machine_line": 0 },
    { "line": 1, "cable": "TCP-CLIENT", "host": "localhost", "port": 5001 }
  ],
  "ethernet": [
    { "switch": "LABNET" }
  ],
  "start": "MANUAL",
  "stop": "ASK",
  "comment": "the first test machine"
}
```

In the window's form each array is one field, entries with `;` between: disks
`SMD.0.0,a.img; FLOPPY.0.1,b.img`, terminals `0,TDV2200; 1,VT100`, HDLC `0,VM:LAB2.0;
1,TCP-CLIENT:localhost:5001; 2,TCP-SERVER:5002; 3,SERIAL:ttyS0`, ethernet `LABNET`. Save
turns the form into the JSON object and the same checks judge it.

## What the early work must keep open (now)

- The window manager has a window kind per content; a `VM console` kind gets its own colour
  and asks before it closes. The close box is already left to the caller, so this fits.
- The start menu takes items from the caller; "Virtual machines" becomes one more item.
- The task manager groups entries; a VM is one group.
- The shell's terminal and a VM console share the console widget (80 x 25, key ring, snapshot).

## NDIX as a machine kind (owner, 2026-12-04)

Analysis: `analysis-ndix-in-sintranx.md` (NDIX boots to its login prompt on plain nd500x today).

- NDIX comes in this phase as one more kind of virtual machine, beside SINTRAN VMs: the same VM
  manager, console window, terminal windows and virtual network. Nothing is built for it before.
- The ND-100 side NDIX talks to (disk, terminals, network) is C code inside nd500x, not a real
  SINTRAN on an emulated ND-100. The owner accepts it for now; it is named as a stand-in in the
  docs and in BUGS.md when the work starts. A real SINTRAN loading NDIX onto the ND-500 is a
  separate, very large piece of work.
- Needed from nd500x then (requests E6-E8 in the analysis): per-machine state with settings passed
  in, a library call for the clean stop, an in-process network link for the switches.
- Still to ask when the phase starts: network choices and default, disk changes kept or thrown
  away, console terminal type (analysis section 8, Q3-Q5).

## Serial port server for VM terminals (owner, 2026-12-04; design decided later)

Every VM (NDIX and SINTRAN VMs alike) can connect its serial ports (console and terminal lines)
to one common serial port server in sintranx. A user connects to that server, picks a machine
and one of its terminals, and is put through to that line.

Ways in the owner named, each to be designed:
- from a sintranx terminal window or the @ prompt, possibly through special sintranx shell
  commands (names and form not decided; they must not clash with SINTRAN's own commands);
- from outside over ssh, probably on its own port, apart from the sintranx shell's ssh port.
- or: always through the sintranx shell - log in over the normal sintranx ssh port, then
  connect to the serial port server from there (one door, one login, no second ssh port).

Questions for when this phase starts: who may connect to which machine's lines (users,
SYSTEM, per-VM rights); one user per line or watching/sharing; what happens to a line nobody
is connected to (kept, buffered, hung up); the command names and the ssh port; whether the
same server also offers the lines to MCP so an AI can test a VM's terminals.

## Requests for the emulators (to the nd-lang session, when this phase starts)

- E1: the CPU number as an INI key and a command-line option, per machine, not only an
  environment variable.
- E2: all machine state in one struct per machine (the table in section 1), the fault jump per
  machine, and no signal handlers inside the library.
- E3: a console interface per terminal that is safe to call from another thread.
- E4: an HDLC line whose far end is a pair of in-process queues, beside TCP and serial.
- E5: more than one ethernet card per process (the 68000 emulator's global state).

## Open questions for the owner (ask when this phase starts)

- Q1: until E2 is done, may each VM run as a child process of sintranx?
- Q2: how should "stop SINTRAN cleanly" work from outside?
- Q3: may a VM keep running when its console window is closed?

## Sources

- nd100x: `src/cpu/cpu.c`, `src/cpu/cpu_instr.c`, `src/devices/`, `src/machine/`,
  `src/devices/hdlc/modem.c`, `docs/ETHERNET.md`, `docs/command-line-options.md`, `config/*.ini`.
- RetroIO: `RetroIO.Link` (`ILinkTransport`, `CodecLink`), `RetroIO.Network.Ethernet`
  (`IEthernetBackend`), `RetroIO.Protocols.Xmsg.Hub` (`HubServer`).
- Hyper-V virtual switches and networking:
  https://learn.microsoft.com/en-us/windows-server/virtualization/hyper-v/plan/plan-hyper-v-networking-in-windows-server
- Hyper-V COM port to a named pipe:
  https://learn.microsoft.com/en-us/powershell/module/hyper-v/set-vmcomport
- Hyper-V export and import:
  https://learn.microsoft.com/en-us/windows-server/virtualization/hyper-v/deploy/export-and-import-virtual-machines
- VirtualBox network modes: https://www.virtualbox.org/manual/ch06.html
- VirtualBox serial ports: https://www.virtualbox.org/manual/ch03.html
- QEMU network and serial back ends: https://www.qemu.org/docs/master/system/invocation.html
