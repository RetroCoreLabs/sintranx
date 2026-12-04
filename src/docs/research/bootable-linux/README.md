# Boot image: sintranx as the only program on a tiny Linux

Research for `../../research-bootable-os.md`, way A ("hidden Linux"). Not part of the build.

A tiny boot image: Ubuntu 22.04's kernel (5.15.0-204, downloaded with `apt-get download`, not
installed), busybox, sintranx with a copy of `build/root` as `/sxroot`, and one test program,
`inputtest.c`. There is no desktop, no log-in and no shell: the start script `init` runs
sintranx, which draws straight to the screen through SDL3's KMSDRM back end (no X11, no
Wayland).

What `init` does:

- loads the graphics, mouse and network drivers, and sets the network up for QEMU's user
  networking (guest 10.0.2.15, gateway 10.0.2.2);
- runs `sintranx --root /sxroot --mcp-address 0.0.0.0`, so the host can reach the MCP server
  through a port forward (the machine is closed; the forward is the only way in);
- when sintranx ends with exit 0 (Shutdown), powers the machine off;
- when sintranx ends any other way, writes `INIT: sintranx stopped with exit N, restart K` to the
  serial port and starts it again after 2 seconds;
- with `sxtest=input` on the kernel command line, runs `inputtest` once instead (lists the input
  devices, draws for 60 s, prints every key and mouse event).

## Make it (WSL, from this folder)

```
make -C ../../../..      # first: build/sintranx must not be stale
sh build-image.sh        # needs debs/ (the three kernel packages) and sintranx's build/
```

Output in `out/`: `vmlinuz` and `initramfs.gz` (`debs/` and `out/` are ignored by git).

## Run it (QEMU on Windows)

QEMU is installed on Windows, in its usual folder under Program Files; WSL has none. Copy
`out/vmlinuz` and `out/initramfs.gz` to a folder with a `run.bat` that starts
`qemu-system-x86_64.exe` with:

```
-m 2048 -smp 4 -kernel vmlinuz -initrd initramfs.gz -append "console=ttyS0 quiet"
-vga virtio -serial file:serial.txt
-netdev user,id=n0,hostfwd=tcp:127.0.0.1:5880-:5800 -device virtio-net-pci,netdev=n0
```

The MCP server inside is then `Sintranx(port=5880)` from `src/tools/sintranx_mcp.py`. Port 5880
is used on the host so it never meets a sintranx on the desktop (5800). For a run without a
window add `-display none` and `-monitor tcp:127.0.0.1:5881,server,nowait`; QEMU's monitor
command `sendkey` then types into the virtual machine only.

## Results

- 2026-12-04, headless (`-display none`): the image boots in about 10 s to `INIT: starting
  sintranx on /sxroot (start 1)` and `MCP server on port 5800`. Through the forward on 5880:
  log-in as SYSTEM with an empty password, `terminal_open` gave terminal 2, `WHO-IS-ON` there
  printed `1 SYSTEM` and `===> 36 SYSTEM`; `tasks_list` showed the SINTRAN core on `/sxroot`,
  the MCP server on `0.0.0.0:5800`, the ND-100 and ND-500 machines. `shutdown` answered
  `shutting down`, the serial log ended `INIT: sintranx ended normally (exit 0), powering off`
  and `reboot: Power down`, and QEMU ended by itself within 2 s.
- Keys: `sendkey shift-l ... ret` through QEMU's monitor typed `LIST-FILES` into the focused
  terminal; the screen read through MCP showed `@LIST-FILES` and the program's `FILE NAME:`
  prompt. Keyboard input reaches sintranx.
- Earlier, `inputtest`: the kernel offers the keyboard (`AT Translated Set 2 keyboard`) and the
  mouse (`ImExPS/2 Generic Explorer Mouse`) as evdev devices; SDL3 chose `kmsdrm` and the
  `opengl` renderer on virtio-gpu.
- Not yet seen: a restart after a crash (nothing in the image makes sintranx crash on purpose).
- Files written while it runs live in memory and are lost at power-off.

## Traps met

- `modprobe --show-depends a b` reads `b` as a parameter of `a`; call it once per module.
- The graphics driver needs modules from outside `drivers/gpu` (cec, rc-core, fbdev helpers);
  the script copies each module's full dependency list instead of whole folders.
- sintranx's normal SDL3 build already has KMSDRM (`SDL_KMSDRM=ON` in its CMake cache, loaded
  at run time), so the image needs no special SDL3 build. QEMU's virtio-gpu works; there is no
  bochs-drm.
- Mesa prints `failed to open zink` at start; sintranx starts after it all the same.
