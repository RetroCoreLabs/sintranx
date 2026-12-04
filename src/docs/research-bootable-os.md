# Research: sintranx as a bootable OS (preliminary)

Status: first look, 2026-12-04. **An idea being researched, not a decision and not a plan of
record.** Nothing is built and nothing is scheduled. The phases and estimates below are
judgement, for the big picture only. Every claim says where it comes
from: **[checked]** read in a source listed below, **[knowledge]** general knowledge not checked
for this document, **[open]** not known yet.

## The question

Can sintranx boot on a PC (or in a virtual machine) with no Windows or Linux visible, with
limits on graphics, discs and network accepted?

## Short answer

Yes. There are three ways; they differ by a factor of about a hundred in work.

| Way | What boots | Drivers come from | Work (judgement) |
|---|---|---|---|
| A. Hidden Linux | a minimal Linux kernel that starts only sintranx | Linux | weeks |
| B. Unikernel | sintranx linked with a small library kernel into one image | the unikernel (few) | months, graphics unknown |
| C. Own kernel | our own kernel, sintranx on top | us | years |

## What sintranx needs from whatever is underneath

Taken from what sintranx uses today [knowledge of the code, not re-checked for this document]:

- **Threads and locks**: the kernel thread, one thread per terminal and program, the ND-100 and
  ND-500 CPUs, later the libwasmvm worker pool. Several CPU cores help.
- **Memory**: plain allocation; no special needs.
- **A clock and timers**.
- **Graphics, keyboard, mouse**: all through SDL3.
- **Files**: ndmonlib keeps SINTRAN files as host files in folders, with `.xat` side files.
- **Network**: TCP for the MCP server (port 5800), the SSH server, later XMSG over TCP.
- **A C library** (memory, strings, files, time).

## Way A: a hidden Linux

The PC boots a small Linux kernel; its first and only program is sintranx. No desktop, no login.

- SDL3 has a back end that draws straight to the graphics card with no window system, called
  KMSDRM. It is chosen with `SDL_VIDEODRIVER=kmsdrm` [checked, SDL forum threads below].
- **Risk found**: one developer reports that with SDL3 on KMSDRM drawing worked but keyboard and
  mouse input did not, with no fix in the thread [checked]. Input without a window system usually
  comes through Linux's evdev devices and may need the right permissions or libudev at build time
  [knowledge, open]. This must be tried before anything else.
- KMSDRM needs libgbm when SDL is built [checked, older SDL2 thread; SDL3 assumed similar, open].
- Everything else is unchanged: threads, files, sockets and SSH work as today.
- Building the image: a tiny root file system holding sintranx, SDL3 and the SINTRAN root, and a
  kernel configured with only the drivers needed. Tools such as Buildroot exist for exactly this
  [knowledge].

Limits: none of note. Linux supports almost every graphics card, disc and network card.

### Result, 2026-12-04 (QEMU, test image in `research/bootable-linux/`)

- A boot image of Ubuntu's kernel, busybox, sintranx and a copy of the SINTRAN root starts
  sintranx as the only program, about 10 s after power-on, on KMSDRM with QEMU's virtio-gpu.
  The start script restarts sintranx when it stops with an error and powers the machine off when
  it ends normally.
- Proved without a window, through the MCP server (forwarded from host port 5880): log-in as
  SYSTEM, a terminal, `WHO-IS-ON` answered with the two SYSTEM sessions, `tasks_list` showed the
  SINTRAN core, both machines and the MCP server; `shutdown` powered the virtual machine off and
  QEMU ended by itself.
- **The input risk above did not show up**: keys typed through QEMU's own monitor (`sendkey`)
  reached the sintranx terminal (`LIST-FILES` and its `FILE NAME:` prompt on the screen read
  through MCP); the mouse had already worked in an earlier test.
- For this, sintranx gained `--mcp-address A` (the MCP server on another address than
  127.0.0.1; used as 0.0.0.0 only inside the closed virtual machine).
- Still open: a crash restart has not been seen; files written live in memory and are lost at
  power-off (no disc yet); real hardware not tried.

## Way B: a unikernel

A unikernel is a kernel built as a library: the program and the kernel become one bootable image,
usually for a virtual machine.

- Unikraft: C programs are supported; a built image runs under QEMU with
  `qemu-system-x86_64 -kernel ... -nographic` [checked].
- Nanos (tool `ops`): builds and runs a bootable image from a program [checked].
- **Gap**: no source found about graphics in either. They are aimed at servers run in virtual
  machines, with no display stack, so SDL3 would need a new back end drawing to a plain frame
  buffer [knowledge, open].
- Threads, sockets and files are offered with limits that differ per unikernel [open].

Limits: virtual machines only in practice; graphics to be written by us.

## Way C: our own kernel

This is classic OS development, the subject of the OSDev wiki. The pieces, roughly in order
[knowledge; the wiki's Getting Started page lists the route]:

1. **Boot**: a ready boot loader. Limine starts a 64-bit kernel and hands over a frame buffer
   (memory to draw into) [checked, Limine Bare Bones page]. GRUB and UEFI are the other choices.
2. **CPU set-up**: 64-bit mode, interrupts, timers.
3. **Memory**: page tables, a physical page allocator, malloc.
4. **Threads**: a scheduler, locks; several cores (SMP) later.
5. **Graphics**: the frame buffer from the boot loader. No graphics card acceleration; that
   means our own SDL3 back end that draws into memory (SDL can render in software [knowledge]).
6. **Keyboard and mouse**: PS/2 is simple, and virtual machines offer it. Real PCs today have only
   USB, which needs a USB host driver (XHCI) - a large job.
7. **Disc**: in a virtual machine a virtio disc is small. On real PCs, AHCI (SATA) or NVMe.
8. **File system**: our own, or FAT/ext2 read and write, under ndmonlib's file layer.
9. **Network**: a card driver (virtio-net or Intel e1000 in virtual machines) plus a TCP/IP stack.
   lwIP is a small, widely used C stack built to be carried to new systems [knowledge].
10. **C library**: newlib or mlibc can be carried to a new kernel [knowledge].
11. **A cross compiler** for the new target.

Limits that make it possible: aim at **one virtual machine type first** (QEMU or Hyper-V). Its
devices are few and documented: frame buffer, PS/2 or virtio input, virtio disc, virtio or e1000
network. Real hardware afterwards, one device at a time.

## What the OSDev wiki says (read 2026-12-04)

wiki.osdev.org blocked the automated browser with a bot check; the same pages were read on
osdev.wiki, which carries the same wiki text (same page names and edit links). [checked] below
means read there.

- **Getting Started**: OS development is "probably one of the most challenging things you can do
  on a computer". Its key advice for us: decide what you actually want; "if your primary interest
  is in UX, or networking, or driver programming, you should think about whether you really need
  ... to write your own OS at all or if you would be just as satisfied developing those things on
  an existing kernel". Do not commit to deadlines. The easiest start for a 64-bit kernel is the
  Limine Bare Bones tutorial [checked]. This supports way A as the default, and ways C/D only for
  their own sake.
- **Creating an Operating System** gives the order of work: cross toolchain, hello-world kernel,
  memory management, interrupts, multithreaded kernel, keyboard, kernel debugger, file system;
  then user space, program loading, system calls, C library; then time, threads, SMP, storage,
  real file systems, graphics, user interface, networking, sound, USB; then porting software and
  self-hosting [checked]. Our phases 3-6 follow this order.
- **GOP (UEFI graphics)**: GOP is a boot-time service and cannot be used after
  ExitBootServices(), "however, the framebuffer provided by GOP persists, so you can continue to
  use it for graphics output in your OS" [checked]. Confirms the frame-buffer claim in way D.
- **UEFI**: UEFI and BIOS are not exclusive; modern boards ship UEFI firmware; QEMU runs UEFI
  with the OVMF firmware image [checked].
- **Serial Ports**: "much easier to implement drivers for than USB, and are still commonly found in
  many x86 systems"; QEMU can send a serial port to a file or the console [checked]. Good for XMSG
  over serial and for kernel debugging.
- **Network Stack**: scan PCI for the card; in emulators the Intel E1000 is a good first driver,
  the RTL8139 is older and simpler; then Ethernet, ARP, IP, TCP on top [checked].
- **Porting Newlib**: newlib needs about 17 system calls as glue (exit, open, read, write, ...)
  and is "one of the easiest ways to get a simple C library into your operating system" [checked].
  For way D those 17 calls could sit on our kernel, below the MON surface.
- **Required Knowledge / Beginner Mistakes**: assembly, C, debugging, version control and
  documentation discipline are assumed; scope and end goals must be defined [checked].

## Way D (optional idea): a new OS with SINTRAN's MON surface on top

Owner's idea, 2026-12-04: a new operating system written from scratch underneath, carrying the
lessons from sintranx, with SINTRAN's monitor calls as its outer surface.

```
  ND-100 programs   ND-500 programs   .snx (WebAssembly)   full ND-100 machine (virtual)
        |                 |                  |                       |
        +---------- MON surface (every subsystem goes through MON) --+
        |            optional native kernel calls for trusted code
  -----------------------------------------------------------------------------
  kernel: memory management, scheduler, threads, file system, network stack
  drivers: frame buffer, keyboard/mouse, disc, serial port, Ethernet, timer
  -----------------------------------------------------------------------------
  boot loader (UEFI) ; PC hardware or a virtual machine
```

- **Subsystems**: nd100x (ND-100 programs), nd500x (ND-500 programs), libwasmvm (.snx), and a
  full virtual ND-100 machine (nd100x with its own devices, booting a real SINTRAN). All reach
  the kernel only through MON, as in sintranx today [design idea].
- **What carries over from sintranx**: ndmonlib (the MON surface), the emulators, libwasmvm, the
  window call MON 175B, the services model, the desktop code (through an SDL3 port).
- **What is new**: everything below the MON surface - that is way C's kernel and drivers, so the
  phases 3-6 estimates apply, plus the work of making ndmonlib run on our kernel instead of host
  files and sockets.

### Serial port for XMSG

- The old PC serial port (the 16550 UART, "COM1") is one of the simplest devices to drive, and
  every virtual machine offers it [knowledge]. Good for XMSG over byte-stuffed serial.
- A USB serial adapter (USB CDC) needs a full USB stack first - much more work [knowledge].
- Many modern PCs have no COM port; a PCIe serial card or a virtual machine gives one.
- **Owner, 2026-12-04: on real machines the serial ports will normally be USB CDC serial
  adapters.** So for real hardware a USB stack is required anyway: a USB host controller driver
  (XHCI on modern PCs), USB device enumeration, and the CDC ACM class driver on top. This moves
  USB from "late, for keyboards" to "needed for XMSG over serial on real hardware".
- Plan that follows: in QEMU, start with the simple emulated COM port (16550) so XMSG over serial
  can be tested early; add USB CDC when moving to real hardware. QEMU can also emulate a USB
  serial device for testing the CDC driver before real hardware [knowledge, to be checked].
- The XMSG byte-stuffing code in ndmonlib does not care which kind of serial port is underneath;
  only the driver below differs.

### Ethernet and TCP/IP

- An embedded TCP/IP stack saves writing TCP/IP: lwIP (BSD licence) and FreeRTOS+TCP (MIT) are
  made to be carried to small systems [knowledge; licences to check].
- **We still need the network card driver underneath**: the stack sends and receives whole
  frames, and something must move them to and from the card. In a virtual machine that is a small
  virtio-net or e1000 driver; on real PCs, one driver per card family (Intel, Realtek) [knowledge].

### Can the PC firmware (UEFI, the BIOS replacement) do the hardware for us?

Only at the start [knowledge, to be confirmed in the UEFI specification]:

- While booting, UEFI offers ready services: a frame buffer (GOP), disc access (Block I/O),
  a simple network card interface (Simple Network Protocol), keyboard input and a serial port.
- An OS normally calls ExitBootServices to take over the machine (interrupts, all CPU cores,
  memory). **After that those services are gone.** Only a few remain: the clock, settings
  variables and restart.
- Staying inside UEFI's boot services forever is possible for a toy (one CPU core, no interrupts
  of our own, slow polled devices), but it does not fit a multi-threaded system.
- What does carry over: the **frame buffer** UEFI set up stays usable after the take-over, so
  basic graphics need no graphics driver. Discs, keyboard, network and serial need our drivers.
- ACPI tables (also from the firmware) describe the machine: CPU cores, interrupt controllers,
  timers, power off. They are read, not called [knowledge].

### Extra risks for way D

- The MON surface was made for 16-bit and 32-bit ND programs; native kernel calls next to it
  must not become a second, drifting interface (the same question as the .snx door).
- Hardware access for the full virtual ND-100 machine (its serial lines, Ethernet, discs) has to
  be wired through our own drivers instead of host files and sockets.
- Size: way D is the largest of all; realistically years, with way A as the fallback all along.

## Can SDL3 stay, or must graphics be written from the ground up?

SDL3 can stay in all three ways [knowledge; to be confirmed by reading SDL3's source].

- **Way A**: SDL3 as it is, with its KMSDRM back end.
- **Ways B and C**: SDL3 is built from separate back ends per system - video, input, threads,
  timers, files - chosen when SDL is built. A new system needs a new set of these small back ends,
  not a new graphics library. SDL's software renderer already draws everything into memory, so the
  video back end only has to copy finished pictures to the boot loader's frame buffer and hand
  over keyboard and mouse events. SDL also has "dummy" and "offscreen" video back ends that show
  the shape of a minimal one.
- The work moves from "graphics from the ground up" to "an SDL3 port": a video back end (frame
  buffer + input), a thread and lock back end on our scheduler, and a timer back end.
- Limit: no graphics card acceleration on our own kernel, only software drawing. sintranx's
  desktop of text windows and simple controls should be fine with that [judgement, not measured].

## How it fits sintranx

- sintranx, ndmonlib, nd100x, nd500x and libwasmvm are plain C; most host access sits in SDL3, the
  file layer and sockets [knowledge]. Those three are what a new base must supply.
- Way A changes almost nothing in sintranx; it is a build and image task.
- Way C would make the "virtual machines" ideas in `plan-virtual-machines.md` possible the other
  way round: a booted sintranx image inside Hyper-V or QEMU.

## Suggestion (for discussion, not a decision)

1. Try way A in QEMU: a small Linux image that starts sintranx on KMSDRM. First test: does
   keyboard and mouse input work (the risk above)?
2. Keep the sintranx code free of new host dependencies, so way C stays open.
3. Revisit way C only as a separate long project, in a virtual machine first.

## Phases (big picture, estimates are judgement for one person-equivalent)

| Phase | Goal | Estimate |
|---|---|---|
| 0 | Research only: this document, read SDL3's back-end layout, try KMSDRM input on a Linux box | days |
| 1 | Way A in QEMU: tiny Linux image that boots straight into sintranx | 1-3 weeks |
| 2 | Way A on a real PC: boot from USB stick, real graphics, disc, network | 1-2 weeks more |
| 3 | Way C proof: own kernel in QEMU boots, draws to the frame buffer, reads PS/2 keys | 1-3 months |
| 4 | Way C runs sintranx in QEMU: threads, memory, SDL3 port, virtio disc, file system | 6-12 months |
| 5 | Way C network: virtio-net + lwIP, SSH and MCP work | 2-4 months |
| 6 | Way C on real PCs: USB (XHCI), AHCI/NVMe, one network card | a year or more |

Phases 3-6 are only worth starting if there is a reason beyond way A (for example: learning,
full control, or a very small image). Way A gives "power on, sintranx" by itself.

## Risks

| Risk | Way | How bad | What reduces it |
|---|---|---|---|
| SDL3 KMSDRM gives no keyboard/mouse input | A | blocks A until solved | test it first (phase 0) |
| Graphics cards without KMS support in the chosen kernel | A | some PCs show nothing | standard Linux drivers; keep a frame-buffer fallback |
| Drivers for real hardware | C | the classic project killer | stay in virtual machines; one device type each |
| Threads and SMP bugs in our own kernel | C | crashes that are hard to find | single core first; many tests in QEMU |
| Our own file system loses SINTRAN files | C | data loss | use a known format (FAT or ext2) and back up |
| TCP/IP correctness and security on the open network | C | SSH open to attack | lwIP; keep the network off until tested |
| Time drain away from sintranx itself | all | other work stops | keep it a side track with its own plan |
| USB stack needed for USB CDC serial (XMSG) on real hardware | C, D | large driver job early | 16550 COM port in QEMU first; USB later |
| Licences (Linux GPL-2, lwIP BSD, newlib mixed, SDL zlib) | A, C | must fit sintranx GPL-2 | check each before use [open] |

## To do (research only)

- Read SDL3's source for how a new platform's back ends are put together; confirm the claim in
  "Can SDL3 stay".
- Find out what SDL3 on KMSDRM needs for keyboard and mouse input.
- List what sintranx calls from the host outside SDL3 (files, sockets, threads, time) - the exact
  surface a new base must supply.
- Try a minimal Linux image (Buildroot or similar) that starts one SDL3 program in QEMU.
- Read further OSDev wiki pages: Limine Bare Bones, Memory Management, Interrupts, PCI, AHCI,
  Virtio, Intel Ethernet i217 (E1000), USB/XHCI, SMP, ACPI.
- Check licences of the candidate pieces against GPL-2.
- Way D: read the UEFI specification on what survives ExitBootServices (frame buffer, runtime
  services) and confirm the claims above.
- Way D: compare lwIP and FreeRTOS+TCP (size, licence, threads, how a card driver plugs in).
- Way D: list what ndmonlib takes from the host today (files, sockets, time), the exact surface
  our kernel would have to provide under it.

## Test machines (owner, 2026-12-04)

- **QEMU first**, for all early low-level kernel testing: it runs UEFI with the OVMF firmware,
  sends a serial port to a file or the console, offers E1000 and virtio devices, and has a
  debugger connection (gdb) [checked for UEFI/OVMF and serial on the OSDev wiki; gdb from
  knowledge].
- **Hyper-V or another virtual PC later**, once the kernel runs in QEMU. Hyper-V offers different
  devices from QEMU (its own synthetic disc and network devices) [knowledge, to be checked], so
  moving there means new drivers or its legacy emulated devices.
- Real PCs only after both.

## Open questions

- SDL3 KMSDRM input: what is needed for it to work?
- Does any unikernel have a frame buffer usable by SDL3?

## Sources

- OSDev wiki, Getting Started (given by the owner): https://wiki.osdev.org/Getting_Started ,
  read as https://osdev.wiki/wiki/Getting_Started
- OSDev wiki pages read (osdev.wiki copy; the same names work on wiki.osdev.org):
  https://osdev.wiki/wiki/Creating_an_Operating_System ,
  https://osdev.wiki/wiki/Beginner_Mistakes , https://osdev.wiki/wiki/Required_Knowledge ,
  https://osdev.wiki/wiki/UEFI , https://osdev.wiki/wiki/GOP ,
  https://osdev.wiki/wiki/Serial_Ports , https://osdev.wiki/wiki/Network_Stack ,
  https://osdev.wiki/wiki/Porting_Newlib
- OSDev wiki, Limine Bare Bones (mirror read through search results):
  https://osdev.wiki/wiki/Limine_Bare_Bones?oldid=6180 and https://wiki.osdev.org/Stivale
- Limine boot loader: https://en.wikipedia.org/wiki/Limine_(bootloader)
- SDL3 on KMSDRM, input problem:
  https://discourse.libsdl.org/t/building-sdl3-for-getting-input-with-kmsdrm-display/62294
- SDL_GPU on KMSDRM (Raspberry Pi 5): https://discourse.libsdl.org/t/sdl-gpu-on-rpi5-and-kmsdrm/58194
- SDL2 without X11: https://discourse.libsdl.org/t/can-we-now-use-sdl2-without-x11/23421
- SDL KMSDRM source: https://skia.googlesource.com/third_party/sdl/+/master/src/video/kmsdrm/SDL_kmsdrmvideo.c
- Unikraft: https://www.github.com/unikraft/unikraft and
  https://www.usenix.org/publications/loginonline/unikraft-and-coming-age-unikernels
- Unikernel tutorial: https://labs.iximiuz.com/tutorials/unikernels-intro-93976514
- Nanos / ops: https://raw.githubusercontent.com/nanovms/ops/master/README.md
