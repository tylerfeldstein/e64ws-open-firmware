#!/bin/sh
# The failsafe made into rollback.scr, the root filesystem compressed, our version, and the sums.
set -eu
boot=$BR2_EXTERNAL_COFFEE_PATH/../boot
"$HOST_DIR/bin/mkimage" -A arm -O linux -T script -C none -n "coffee failsafe" -d "$boot/rollback.cmd" "$BINARIES_DIR/rollback.scr"
gzip -9 -n -c "$BINARIES_DIR/rootfs.ext4" > "$BINARIES_DIR/rootfs.ext4.gz"
# Our version, which the update package carries (../../update/package.py).
cp "$TARGET_DIR/usr/share/coffee/version" "$BINARIES_DIR/version"
(cd "$BINARIES_DIR" && sha256sum rollback.scr rootfs.ext4 rootfs.ext4.gz > sha256sums)
