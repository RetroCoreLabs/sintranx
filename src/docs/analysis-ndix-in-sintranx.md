# Analysis: booting NDIX inside sintranx (research only, nothing built)

Next: nothing to build yet. The owner decides the options at the end; the work fits the later
virtual-machine phase (`plan-virtual-machines.md`).

## What the owner asked (2026-12-04)

Boot NDIX inside sintranx on an ND-500 CPU: start and stop it, a console, connect to its
terminals, and maybe network access. Find out what that needs and whether it belongs with the
"virtual machine" plan.

## 1. What NDIX is and where it lives

- NDIX is Norsk Data's 4.3BSD Unix for the ND-500/ND-5000 ("NDIX Release 3 GENERIC #1: options:
  INET QUOTA SVID", printed by the boot below). The kernel source and disk images are kept
  outside this repository, in the NDIX-C preservation tree on the owner's machine. That source is
  frozen: nobody edits it; faults are fixed in the emulator.
- The kernel `vmunix` is a separate-I/D a.out built with the pcc-nd500 toolchain. Disk images are
  big-endian 4.3BSD file systems. `rootfs_full.img` (70 MB) holds a full system and carries its own
  `/vmunix`, so the image is all a boot needs (nd500x `--help`, and measured below).

## 2. What NDIX needs from the machine

NDIX has no device drivers that touch hardware. Every device is a request to the ND-100 front
end, a "fecall" (the kernel's MON 600 interface): disk (`io/di.c`), tape (`io/ct.c`, `io/mt.c`),
terminals (`io/mx.c`) and XMSG (`if/xg.c`). Source: nd500x `src/cpu/nd500_host.h` header comment;
the request formats are written down in nd500x `docs/NDIX_FECALL_MON600_SPEC.md`.

So NDIX needs:

| Need | What it is | Where nd500x has it |
|---|---|---|
| ND-500 CPU with both MMUs, traps, domains | the real CPU model | nd500x `src/cpu` |
| Memory | 16 MB reported (`real mem = 16777216` in the boot) | nd500x machine |
| What SINTRAN does before the ND-500 starts | build page and domain tables, load the kernel, set the trap registers | `src/machine/nd500_ndix_boot.c` (`nd500_ndix_boot`, about 1,100 lines) |
| FE_INIT, disk, console, clock, tape | answers to the fecalls | `src/cpu/nd500_fecall.c` (about 1,950 lines) |
| Terminals | up to 9 local lines (console, tty01..tty08); each also needs `/dev` and `/etc/ttys` in the image | `src/frontend/nd500x/nd500x_ndix.c` lines 360-385 |
| Network | NDIX has no network card; it talks XMSG to a media server `*ENUM0` that on a real machine runs on the ND-100 | `src/cpu/nd500_xmsg.c`, `nd500_xring.c`, `nd500_ethhub.c`; uplinks in `src/frontend/nd500x/uplink_tap.c`, `uplink_tcp.c` |
| Clean stop | the kernel's own `boot()` (sync the disks, then halt) | `nd500x_ndix_halt_guest`, debugger command `ndix-halt` |

**Does NDIX need an ND-100?** On a real machine, yes: the ND-100 runs SINTRAN, which loads the
ND-500, builds its tables and answers every fecall over the 3022 bus / 5MPM shared memory. In
nd500x there is no ND-100: the C code above plays the ND-100's part. The header of
`nd500_ndix_boot.h` says this itself ("Every function here does a job that on real hardware
belongs to the ND-100 running SINTRAN ... these are the functions that get REPLACED by the ND-100
actually doing them"). The plan for that is the NDIX-C note
`PLAN_TWO_MACHINES_IN_ONE_WASM_2026-08-08.md`: interface 1 (host services: disk, settings) is done
as `Nd500HostOps`; interface 2 (`nd500_fe_port`, the front-end machine) has the C answers today and
"a real ND-100 running SINTRAN over 3022/octobus" from its milestone M5 on. Which ND-100 program
answered NDIX's fecalls on a real machine is not known (not verified).

This matters for the house rule "emulate the mechanism, not the answer": the fecall answers are a
stand-in for the ND-100 side. The ND-500 CPU itself runs the real kernel. The owner should decide
whether that is acceptable for a sintranx feature (question Q1 below).

## 3. Measured: NDIX boots on plain nd500x today

Measured 2026-12-04 in WSL with nd500x `build/bin/nd500x` built 2026-12-03 (nd500x commit
e0f891b), on a copy of `rootfs_full.img` in a scratch folder, `ND500X_DISK_RW=cow` so the copy was
not written, command `nd500x --ndix <image>`, console on stdin. The scratch folder was deleted
afterwards; every run ended by itself or by `timeout`.

1. **Default boot** (`--ndix` sets `ND500X_NOXMSG=1`): banner, `root on di0`, 16 MB, `/etc/rc`,
   login prompt in under 40 seconds (the input was sent at 40 s and the prompt was there; the exact
   time was not measured). Logged in as root; `ls /` and `ps ax` worked: swapper, init,
   pagedaemon, inetd, update, the shell, and a getty on each of tty01..tty08. `xgattach: bad
   completion code 01 from feidev` (XMSG switched off on purpose), so `ifconfig -a` finds no
   interface. `uname` does not exist in this NDIX.
2. **With XMSG on** (`ND500X_NOXMSG=0 ND500X_ETH_UPLINK=loop`): after `etconfig et0 ...` and
   `ifconfig et0 inet 223.255.254.8 -trailers up`, `et0` is `UP,BROADCAST,NOTRAILERS,RUNNING`.
   The boot also printed `et1: bad xgopen(), errno = 0x00000006` (not looked into). Traffic over a
   real uplink was not tested in this run; nd500x `docs/NDIX-NETWORKING.md` reports host ping and
   telnet working over a Linux TAP since 2026-08-10.
3. **Clean stop**: `~ndix-halt` typed on the console gave `syncing disks... done`, `[ndix] guest
   halted, disk image is consistent`, and the process exited on its own (exit code 0).

The ndix-kernel skill text that still says the boot stops at `/etc/init` (2026-07-28) is out of
date.

## 4. How sintranx runs the ND-500 today, and what is missing for NDIX

- sintranx links nd500x's run-one-program library (`nd500_run.h`): `subsys/nd500/nd500.c` starts a
  machine and CPU for each program run (`nd500_run_machine_start`, `nd500_run_machine_stop`), up to
  `SX_ND500_MACHINES` (16, `subsys/nd500/nd500.h:18`) at once, all in the one process. Every MON
  call goes to ndmonlib on the kernel thread. NDIX is different: it never makes SINTRAN MON calls;
  it makes fecalls, and it runs for hours, not for one program.
- The NDIX code in nd500x is not ready to be embedded as several machines in one process:
  - module-level state: 21 static variables in `nd500_fecall.c` (disk sector size, tape, console
    queue, init flag ...), 11 in `nd500_xmsg.c` (sub-devices, ports, receive queue), 4 in
    `nd500_ndix_boot.c`, 6 in `nd500x_ndix.c` (the tty table and telnet server). Counted with
    `grep "^static [^(]*;"`, so an estimate of size, not a full list.
  - `nd500_host.h` says "ONE HOST PER PROCESS" by design: the host services are a module-level
    pointer, "revisit only if a second ND-500 ever has to exist side by side".
  - settings come from environment variables (`ND500X_DISK`, `ND500X_NOXMSG`, `ND500X_ETH_UPLINK`,
    `ND500X_DISK_RW` ...), read once and cached (`nd500_settings()`). Environment variables are
    per process, so two NDIX machines with different disks cannot be set up this way.
  - the clean stop runs a debugger command string (`nd500_cmd_execute(m, "ndix-halt", ...)`),
    not a library call.
- What already fits a library:
  - `nd500_ndix_boot(m, cfg)` takes ordinary arguments and does NOT start the CPU ("Running it is
    the caller's business") - written for the browser build, which has no main().
  - terminals are a clean pair: `nd500_fecall_tty_input(unit, buf, len)` ("any thread may" call
    it, `nd500_fecall.h:19`) and `nd500_fecall_set_tty_output(unit, fn, ctx)`. The telnet bridge in
    `nd500x_ndix.c` is about 100 lines built on exactly these two; a sintranx window can use the
    same two.
  - the disk goes through `Nd500HostOps` callbacks (byte offsets, up to 16 units), so sintranx can
    serve the image itself, including copy-on-write.
  - the network goes through one uplink slot (`nd500_xmsg_set_uplink`).

## 5. How it fits the virtual-machine plan

`plan-virtual-machines.md` describes a VM as "a whole SINTRAN III of its own, with its own disks.
Nothing inside a VM uses ndmonlib." NDIX matches all of that except the operating system:

| VM plan item | SINTRAN VM | NDIX VM |
|---|---|---|
| machine kind | ND-100 (+ ND-500/5000) in nd100x | ND-500 in nd500x, front end in C |
| disks | SMD/SCSI/floppy images | one or more FFS images (fecall disk, 16 units) |
| console window, 80 x 25, warns on close | yes | yes; TDV console with `TERM=nd320`, or the VT100 model with `TERM=vt131` (the image's `vt100` entry has dead arrow keys, ndix-kernel skill) |
| more terminals as windows | SINTRAN terminals | tty01..tty08 |
| clean stop from outside | not known yet (VM plan Q2) | known and measured: `ndix-halt` |
| HDLC cables | yes | no HDLC in NDIX |
| ethernet switch port | ND-100 Ethernet II card (68000 emulator, one per process) | XMSG `*ENUM0` media server, one uplink per process |
| CPU number | VERSN PROM | the ND-100 system number goes into the MAC (`08:00:26:<sysno-lo>:<sysno-hi>:00`) |

So one VM model serves both: a VM has a machine kind, disks, terminals, a console, network ports
and a stop method; NDIX is one more machine kind. The VM manager, the console window kind, the
switch editor and the task-manager group are the same. NDIX is in fact the EASIER first machine:
it boots, stops cleanly, and its devices are already behind small interfaces, while a SINTRAN VM
needs the large nd100x globals work (VM plan E2) first.

The network part fits section 5 of the VM plan directly: NDIX's uplink speaks RETH (the same
2-byte-length frames as RetroServer's COSMOS hub on TCP 5010), so an NDIX VM can plug into the
same virtual switch as a SINTRAN VM's Ethernet II card. Whether SINTRAN (COSMOS) and NDIX can talk
to each other on that wire is not verified.

## 6. Start, stop, console, terminals, network

- **Start**: build the machine, `nd500_ndix_boot`, then run the CPU on a thread of its own (not the
  kernel thread: NDIX makes no ndmonlib calls, and a CPU loop on the kernel thread would stop every
  terminal).
- **Stop**: the clean way is the kernel's own `boot()` as `ndix-halt` does; it ends with FE_EXIT,
  so sintranx knows when the disks are safe. Needs a library call instead of a debugger command
  string. "Power off" (no sync) is the other choice; with a copy-on-write disk nothing is lost
  from the original image.
- **Console window**: a VM console window bound to unit 0 through the two tty calls.
- **Terminals**: each of tty01..tty08 a window on demand, the same way. A getty already waits on
  every line in `rootfs_full.img`. Remote lines (tty81 up, hard carrier) do not finish opening yet
  (`nd500x_ndix.c` comment) and are not offered.
- **Ways in from outside sintranx**: nd500x already has a telnet server for the guest ttys
  (`--telnet`). sintranx already has an ssh server for SINTRAN terminals. Mapping an ssh login to
  an NDIX tty is possible in principle; not examined.
- **Network**, in rising risk:
  - none (default today, `ND500X_NOXMSG=1`);
  - private switch: only VMs inside sintranx (an in-process uplink; does not exist yet, the slot
    takes one function table);
  - RETH over TCP to RetroServer's hub or another emulator (`uplink_tcp.c`, works on Windows too);
  - host network through a Linux TAP (`uplink_tap.c`, Linux only, creating the TAP needs root via
    nd500x `tools/ndix-tap.sh`). This opens a 1988 Unix with telnet, rlogin, ftp and no modern
    security to whatever can reach the TAP. Keep it host-only by default; bridging to a real
    network is a deliberate step by the owner.
  - NAT (NDIX reaching the internet without a TAP and without root) does not exist in nd500x; it
    would need a user-mode IP stack (like QEMU's "user" networking). Large work, not examined.
  - Two NDIX traps to keep in mind (ndix-networking skill): `-trailers` on both ends or all IP
    between two NDIX machines dies; root cannot log in over the network (use the `ndix` user).

## 7. Options

### A. Wait: NDIX becomes one machine kind of the VM phase (recommended)

Do nothing now beyond keeping the VM design open for a second machine kind. When the VM phase
starts, build the VM manager, console window kind and switches once, for both SINTRAN and NDIX,
with NDIX as the first machine to boot inside it.
- Work now: none. Later in nd500x (emulator work, by whichever session owns the emulators then):
  per-machine fecall/XMSG/tty state in one struct, settings passed in instead of environment
  variables, a library call for the clean stop, an in-process uplink - estimated days, not weeks
  (about 40 static variables over four files; the interfaces exist). In sintranx: the VM shell
  (shared with SINTRAN VMs) plus about the size of the telnet bridge for the tty windows.
- Risk: low; nothing is built twice.

### B. NDIX first, as an early single machine in sintranx

Before the VM phase, let sintranx run ONE NDIX machine in its process (the nd500x state is
module-level, so one is what works without the refactor), with a console window and tty windows.
- Work: small to medium; one machine only, settings still through environment variables set by
  sintranx before start.
- Risk: medium. It builds a one-off path the VM phase must later replace, and process-wide
  settings inside sintranx's one process are fragile. It does give an early, visible result.

### C. NDIX as a child process (nd500x `--ndix --telnet`), sintranx windows connect over telnet

- Work: small; nd500x already does all of it.
- Risk: goes against "sintranx is one process" (the same question as VM plan Q1); a telnet hop
  for every terminal; stop needs a control channel.

### D. Real ND-100 + ND-500 pair: SINTRAN on nd100x loads NDIX onto the ND-500

The only option without the C stand-in for the ND-100 side.
- Work: very large and partly unknown: the 3022/5MPM interface is milestone M5 in the two-machine
  plan, and which ND-100 program served NDIX on a real machine is not known.
- Risk: high; not something to plan around now. Option A does not block it: the front-end port
  (interface 2) is exactly where this would plug in later.

**Recommendation: A**, with the nd500x per-machine work queued as emulator requests (E6-E8 below)
so it can be done whenever the emulator work is scheduled. If the owner wants something to show
early, B for one machine, knowing it is replaced later.

Proposed emulator requests to add to the VM plan when the phase starts:
- E6: NDIX state per machine (fecall, XMSG, ttys), settings as arguments, not environment
  variables.
- E7: a library call for the clean NDIX stop (today a debugger command string).
- E8: an in-process uplink so a sintranx virtual switch can carry NDIX frames.

## 8. Open questions for the owner (plain words)

- Q1. On a real machine the ND-100 running SINTRAN answers every disk, terminal and network
  request NDIX makes. In nd500x that part is written in C, and it also builds the ND-500's tables
  instead of SINTRAN. The ND-500 CPU itself runs the real NDIX kernel. Is a VM with that C front
  end acceptable for sintranx, or must NDIX only come once a real SINTRAN on an emulated ND-100
  drives the ND-500?
- Q2. Should NDIX wait for the VM phase (option A), or come earlier as one machine (B)?
- Q3. Network: which of none / only between VMs / RetroServer hub / host network (needs root on
  Linux) should an NDIX VM offer, and which should be the default?
- Q4. Disks: should an NDIX VM write into its image (changes kept) or run on a scratch copy that
  is thrown away on stop (nd500x `ND500X_DISK_RW=cow`), and which is the default?
- Q5. Terminal type: should the NDIX console be a TDV 2200 window (set `TERM=nd320` in NDIX) or a
  VT100 window (`TERM=vt131`)? The image's own default `vt100` entry has dead arrow keys.

## Sources

- nd500x: `src/frontend/nd500x/nd500x.c` (`--help` text, lines 56-137), `nd500x_ndix.c`,
  `src/machine/nd500_ndix_boot.h` and `.c`, `src/cpu/nd500_host.h`, `nd500_fecall.c` and `.h`,
  `nd500_xmsg.c`, `docs/NDIX_FECALL_MON600_SPEC.md`, `docs/NDIX-NETWORKING.md`.
- sintranx: `subsys/nd500/nd500.c`, `nd500.h`, `app/console.c` (TDV 2200 and VT100 models),
  `docs/plan-virtual-machines.md`, `docs/ssh-server.md`.
- NDIX-C notes (outside this repository): `PLAN_TWO_MACHINES_IN_ONE_WASM_2026-08-08.md`.
- Boot runs: section 3, 2026-12-04.
