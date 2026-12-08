#!/bin/sh
# What the stock boot.scr loads from the partition it boots (the hardware map, "The boot"): /boot/zImage,
# /boot/HEM-HSG-HMI-P01.100.dtb, and /boot/HEM-HSG-HMI-P01_scl_env.txt naming the revisions. Our device tree
# takes the stock name, so that the stock script finds it.
set -eu
target=$1
mkdir -p "$target/boot/firmware"
cp "$BINARIES_DIR/zImage" "$target/boot/zImage"
cp "$BINARIES_DIR/stm32mp151a-hem-hsg-hmi-p01.dtb" "$target/boot/HEM-HSG-HMI-P01.100.dtb"
printf 'scl=100\n\n' > "$target/boot/HEM-HSG-HMI-P01_scl_env.txt"

# SSH: sign-in as root by my key alone (rcS starts Dropbear with every password refused). build.sh hands the
# public key in as COFFEE_AUTHORIZED_KEYS.
[ -s "${COFFEE_AUTHORIZED_KEYS:-}" ] || { echo "post-build: COFFEE_AUTHORIZED_KEYS names no public key" >&2; exit 1; }
install -d -m 0700 "$target/root/.ssh"
install -m 0600 "$COFFEE_AUTHORIZED_KEYS" "$target/root/.ssh/authorized_keys"

# The update: the public half of my signing key, the one key SWUpdate verifies a package with. build.sh hands it
# in as COFFEE_SWUPDATE_PUBLIC_KEY; the private half never leaves the Mac.
[ -s "${COFFEE_SWUPDATE_PUBLIC_KEY:-}" ] || { echo "post-build: COFFEE_SWUPDATE_PUBLIC_KEY names no public key" >&2; exit 1; }
grep -q "BEGIN PUBLIC KEY" "$COFFEE_SWUPDATE_PUBLIC_KEY" || { echo "post-build: COFFEE_SWUPDATE_PUBLIC_KEY is not a public key" >&2; exit 1; }
install -D -m 0644 "$COFFEE_SWUPDATE_PUBLIC_KEY" "$target/etc/swupdate/public.pem"
# The mount point of our data partition (coffee-data), and where it is seen once ours has replaced the stock system:
# rcS binds /data/coffee over /var/lib/coffee, where the programs keep their files, with the root filesystem read-only.
mkdir -p "$target/data" "$target/var/lib/coffee"
# The web app, built by build.sh into what COFFEE_UI names: coffee-app serves it from /usr/share/coffee-app/ui.
[ -s "${COFFEE_UI:-}/index.html" ] || { echo "post-build: COFFEE_UI names no built web app" >&2; exit 1; }
rm -rf "$target/usr/share/coffee-app/ui"
mkdir -p "$target/usr/share/coffee-app"
cp -r "$COFFEE_UI" "$target/usr/share/coffee-app/ui"
# The time zone: /etc/localtime a link to /run/localtime, which the control program points at the zone of its setting
# at each start, so that it is set with the root filesystem read-only. Until then, and with none, it is UTC.
ln -sfn ../run/localtime "$target/etc/localtime"
