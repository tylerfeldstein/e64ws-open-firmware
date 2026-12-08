#!/bin/sh
# Runs rollback.cmd in U-Boot 2022.04, the grinder's own version (the hardware map, "The boot"), built as its
# sandbox, against a disk image whose first partition is FAT and holds env.bin, as partition 1 does on the grinder.
# The script is run as it is, but for `mmc`, which in the sandbox is `host`. The sandbox is built once into the
# Docker volume coffee-uboot-sandbox. Then the same checks are run on a broken copy of the script, which must fail.
#
#   sh boot/test.sh
set -eu

leaf=$(cd "$(dirname "$0")" && pwd)

if [ "${1:-}" = --inside ]; then
	apt-get update -qq >/dev/null
	DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends ca-certificates curl gcc make bison flex \
		libssl-dev python3 python3-setuptools bc libgnutls28-dev uuid-dev libsdl2-dev pkg-config libc6-dev \
		dosfstools mtools fdisk xz-utils >/dev/null 2>&1
	cd /sandbox
	# The sandbox with legacy images, which its FIT signing turns off by default: the grinder's own boot.scr is one [live].
	if ! grep -qx CONFIG_LEGACY_IMAGE_FORMAT=y u-boot-2022.04/.config 2>/dev/null || [ ! -x u-boot-2022.04/u-boot ]; then
		[ -d u-boot-2022.04 ] || curl -sSfL --max-time 300 https://github.com/u-boot/u-boot/archive/refs/tags/v2022.04.tar.gz | tar -xz
		make -s -C u-boot-2022.04 sandbox_defconfig
		echo CONFIG_LEGACY_IMAGE_FORMAT=y >> u-boot-2022.04/.config
		make -s -C u-boot-2022.04 olddefconfig
		make -s -C u-boot-2022.04 -j8 u-boot tools > build.log 2>&1 || { tail -n 30 build.log; exit 1; }
	fi
	uboot=/sandbox/u-boot-2022.04/u-boot
	mkimage=/sandbox/u-boot-2022.04/tools/mkimage
	cd /tmp

	# A disk whose partition 1 is FAT, written and read through mtools at its offset.
	disk() {
		rm -f disk.img
		dd if=/dev/zero of=disk.img bs=1M count=40 2>/dev/null
		echo 'start=2048, type=c' | sfdisk -q disk.img
		mkfs.vfat -S 512 --offset 2048 disk.img 38000 >/dev/null
	}
	part=disk.img@@1M
	# loadaddr is the sandbox's own load address, 0, as on the grinder it is the STM32MP15's, 0xc2000000: the stock
	# boot.scr loads rollback.scr at ${loadaddr} and runs it with a bare `source`, which runs what is at that address.
	uboot() { $uboot -c "host bind 0 /tmp/disk.img; setenv bootdev 0; setenv loadaddr 0x0; $1" 2>&1; }
	# The stock environment as the grinder has it: only ustate [live], and bootsystem as given.
	env_with() { uboot "env delete bootsystem; setenv ustate 0; $1 env export -c -s 0x20000 0x100000 ustate bootsystem coffee_boots; fatwrite host 0:1 0x100000 /env.bin 0x20000" >/dev/null; }
	# The first lines of the stock boot.scr (the decompiled stock's boot/boot.scr.txt), with host for mmc, then what it would boot.
	boot() { uboot "setenv filesize; setenv do_rollback 'setenv rollback true ; fatload host \${bootdev}:1 \${loadaddr} rollback.scr && source'; run do_rollback; test \"\${filesize}\" = 0 && echo stopped; test -n \"\${bootsystem}\" || setenv bootsystem A; fatload host \${bootdev}:1 \${loadaddr} /env.bin; env import -c \${loadaddr} \${filesize}; echo bootsystem=\${bootsystem} coffee_boots=\${coffee_boots}" | tr -d '\r' | grep -E '^(bootsystem=|coffee:|stopped)'; }
	sum() { mcopy -o -i $part ::/env.bin /tmp/env.out && sha256sum < /tmp/env.out; }

	checks() {
		sed 's/\bmmc\b/host/g' "$1" > /tmp/rollback.cmd
		$mkimage -A arm -O linux -T script -C none -d /tmp/rollback.cmd /tmp/rollback.scr >/dev/null
		ok=0
		expect() { if echo "$2" | grep -qx -- "$3"; then echo "ok    $1"; else echo "FAIL  $1: wanted '$3', got '$(echo "$2" | tail -n 1)'"; ok=1; fi; }
		disk; mcopy -i $part /tmp/rollback.scr ::/rollback.scr
		env_with "setenv bootsystem B;"
		for n in 1 2 3; do expect "B, boot $n of 3" "$(boot)" "bootsystem=B coffee_boots=$n"; done
		expect "B, boot 4: back to A, count 0" "$(boot)" "bootsystem=A coffee_boots=0"
		expect "then A stays A" "$(boot)" "bootsystem=A coffee_boots=0"

		env_with "setenv bootsystem B; setenv coffee_boots 2;"
		boot >/dev/null
		uboot "fatload host 0:1 0x100000 /env.bin && env import -c 0x100000 \${filesize}; setenv coffee_boots 0; env export -c -s 0x20000 0x100000 ustate bootsystem coffee_boots; fatwrite host 0:1 0x100000 /env.bin 0x20000" >/dev/null
		expect "a good start's reset to 0 begins the count again" "$(boot)" "bootsystem=B coffee_boots=1"

		env_with ""
		before=$(sum); boot >/dev/null
		expect "bootsystem unset: env.bin not written" "$(sum)" "$before"
		env_with "setenv bootsystem A;"
		before=$(sum); boot >/dev/null
		expect "bootsystem A: env.bin not written" "$(sum)" "$before"

		env_with "setenv bootsystem B;"
		mcopy -o -i $part ::/env.bin /tmp/env.out
		printf 'X' | dd of=/tmp/env.out bs=1 seek=100 conv=notrunc 2>/dev/null
		mcopy -o -i $part /tmp/env.out ::/env.bin
		before=$(sum); boot >/dev/null
		expect "a damaged env.bin is left as it is" "$(sum)" "$before"

		mdel -i $part ::/env.bin
		expect "no env.bin: U-Boot goes on, nothing written" "$(boot; mdir -b -i $part ::/ | grep -c env.bin || true)" "0"
		return $ok
	}

	echo "== rollback.cmd"
	checks /src/rollback.cmd || exit 1
	echo "== a broken copy, which never sends B back to A: these must fail"
	sed 's/-gt 3/-gt 30/' /src/rollback.cmd > /tmp/broken.cmd
	if checks /tmp/broken.cmd; then echo "FAIL  the broken copy passed: the checks see nothing"; exit 1; fi
	echo "ok    the broken copy was caught"
	exit 0
fi

timeout 1500 docker run --rm -v coffee-uboot-sandbox:/sandbox -v "$leaf":/src:ro debian:bookworm-slim sh /src/test.sh --inside
