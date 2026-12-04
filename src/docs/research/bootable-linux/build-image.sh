#!/bin/sh
# build-image.sh - make a tiny Linux boot image (kernel + initramfs) that starts sintranx (or inputtest).
# Research only, see README.md. Run from this folder in WSL. Output goes to out/ (ignored by git).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
KVER=5.15.0-204-generic
DEBS="$HERE/debs"
OUT="$HERE/out"
ROOT="$OUT/root"
REPO=$(cd "$HERE/../../../.." && pwd)
SDL_SRC="$REPO/src/external/SDL"
SDL_LIB="$REPO/build/external/SDL/libSDL3.a"

rm -rf "$OUT"
mkdir -p "$OUT/kernel" "$ROOT"

# 1. Unpack Ubuntu's kernel and modules (downloaded with apt-get download, not installed).
for d in "$DEBS"/*.deb; do
    dpkg-deb -x "$d" "$OUT/kernel"
done
cp "$OUT/kernel/boot/vmlinuz-$KVER" "$OUT/vmlinuz"

# 2. Only the module folders the test needs: graphics, input, virtio, helpers.
M="lib/modules/$KVER"
# Copy each wanted module with everything it depends on (as modprobe resolves it).
depmod -b "$OUT/kernel" "$KVER"
WANT="virtio_gpu psmouse virtio_net usbhid hid_generic"
# One module per modprobe call: extra names would be read as module parameters.
for ko in $(for w in $WANT; do modprobe -d "$OUT/kernel" -S "$KVER" --show-depends "$w"; done |
            awk '$1=="insmod"{print $2}' | sort -u); do
    rel=${ko#"$OUT/kernel/"}
    mkdir -p "$ROOT/$(dirname "$rel")"
    cp "$ko" "$ROOT/$rel"
done
cp "$OUT/kernel/$M"/modules.order "$OUT/kernel/$M"/modules.builtin* "$ROOT/$M/"
depmod -b "$ROOT" "$KVER"

# 3. The test program, linked with sintranx's own SDL3 build (KMSDRM is on there).
gcc -O2 -o "$ROOT/inputtest" "$HERE/inputtest.c" -I"$SDL_SRC/include" "$SDL_LIB" \
    -lm -lpthread -ldl

# 3b. sintranx itself and a SINTRAN root for it (copied from the build's make-run root).
cp "$REPO/build/sintranx" "$ROOT/sintranx"
cp -r "$REPO/build/root" "$ROOT/sxroot"

# 4. Shared libraries: what the program needs, plus what SDL loads at run time for KMSDRM.
copy_lib() {
    [ -e "$1" ] || return 0
    mkdir -p "$ROOT$(dirname "$1")"
    cp -L "$1" "$ROOT$1"
    ldd "$1" 2>/dev/null | awk '/=> \//{print $3} /^\t\/lib/{print $1}' | while read -r dep; do
        [ -e "$ROOT$dep" ] || copy_lib "$dep"
    done
}
L=/usr/lib/x86_64-linux-gnu
copy_lib "$ROOT/inputtest" 2>/dev/null || true
for f in $(ldd "$ROOT/inputtest" "$ROOT/sintranx" | awk '/=> \//{print $3} /^\t\/lib/{print $1}'); do
    copy_lib "$f"
done
for f in "$L"/libdrm.so.2 "$L"/libgbm.so.1 "$L"/libEGL.so.1 "$L"/libEGL_mesa.so.0 \
         "$L"/libGLESv2.so.2 "$L"/libGL.so.1 "$L"/libudev.so.1 "$L"/libglapi.so.0 \
         "$L"/dri/virtio_gpu_dri.so "$L"/dri/kms_swrast_dri.so "$L"/dri/swrast_dri.so \
         "$L"/gbm/dri_gbm.so; do
    copy_lib "$f"
done
mkdir -p "$ROOT/usr/share/glvnd/egl_vendor.d"
cp /usr/share/glvnd/egl_vendor.d/*.json "$ROOT/usr/share/glvnd/egl_vendor.d/" 2>/dev/null || true
mkdir -p "$ROOT/lib64"
cp -L /lib64/ld-linux-x86-64.so.2 "$ROOT/lib64/"

# 5. busybox and the start script.
mkdir -p "$ROOT/bin" "$ROOT/sbin" "$ROOT/proc" "$ROOT/sys" "$ROOT/dev" "$ROOT/run" "$ROOT/tmp"
cp /usr/bin/busybox "$ROOT/bin/busybox"
for c in sh mount modprobe ls cat poweroff sleep mkdir echo ip grep sync loadkmap; do
    ln -sf busybox "$ROOT/bin/$c"
done
# Norwegian console keymap (console-data, no-latin1), loaded by init; SDL reads the console keymap.
loadkeys -b no-latin1 > "$ROOT/no.bmap"
cp "$HERE/init" "$ROOT/init"
chmod +x "$ROOT/init"

# 6. Pack the initramfs.
(cd "$ROOT" && find . | cpio -o -H newc --quiet | gzip -1) > "$OUT/initramfs.gz"
echo "Made $OUT/vmlinuz and $OUT/initramfs.gz"
