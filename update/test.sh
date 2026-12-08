#!/bin/sh
# The update and the data partition on the bench, with nothing of the grinder's touched. SWUpdate and libubootenv, at
# the versions and sums the image is built with (../os/newer-packages/), are built here as ../os/board/swupdate.config
# sets SWUpdate, once, into the Docker volume coffee-update-bench. The eMMC's partitions are files at their own names,
# /dev/mmcblk1p4 and p5; U-Boot's environment is /boot/firmware/env.bin, as on the grinder. coffee-update and
# coffee-data are run as they are, under BusyBox's shell. Then a disk with the grinder's partitions is booted in U-Boot
# 2022.04's sandbox, the grinder's version, with the stock boot.scr's lines and our rollback.scr (../boot/test.sh builds
# it into the Docker volume coffee-uboot-sandbox: run that first).
#
# What it shows: a good package verifies and installs into the other slot and boots there, and is confirmed; a
# package signed by another key, a damaged one, a downgrade and one for a slot that holds the stock system are
# refused, each writing nothing; a boot of the new slot that never confirms goes back to the old slot; the data
# partition is formatted only where it may be, and an update leaves it as it was; the web interface's upload in
# chunks. Then the same rollback checks on a broken rollback.scr, which must fail.
#
#   sh update/test.sh
set -eu

leaf=$(cd "$(dirname "$0")" && pwd)
firmware=$(cd "$leaf/.." && pwd)

if [ "${1:-}" = --inside ]; then
	apt-get update -qq >/dev/null
	DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends ca-certificates curl gcc make cmake \
		pkg-config libconfig-dev libjson-c-dev libssl-dev zlib1g-dev libyaml-dev libext2fs-dev e2fsprogs openssl \
		python3 dosfstools mtools fdisk busybox libsdl2-2.0-0 libgnutls30 libuuid1 >/dev/null 2>&1
	[ -x /sandbox/u-boot-2022.04/u-boot ] || { echo "no U-Boot sandbox in coffee-uboot-sandbox: run sh boot/test.sh first"; exit 1; }
	uboot_bin=/sandbox/u-boot-2022.04/u-boot
	mkimage=/sandbox/u-boot-2022.04/tools/mkimage

	# libubootenv and SWUpdate, at the versions and sums of ../os/newer-packages/, as the image has them.
	cd /bench
	fetch() {  # fetch URL FILE: the sum is the one in newer-packages/'s hash file
		sum=$(awk -v f="$2" '$1 == "sha256" && $3 == f { print $2 }' /src/os/newer-packages/*/*.hash)
		[ -n "$sum" ] || { echo "$2: no sum in newer-packages"; exit 1; }
		[ -s "$2" ] || curl -sSfL --max-time 300 -o "$2" "$1"
		echo "$sum  $2" | sha256sum -c --quiet || { echo "$2: not the sum the image is built with"; rm -f "$2"; exit 1; }
	}
	ubootenv=libubootenv-$(cat /src/os/newer-packages/libubootenv/version)
	swupdate=swupdate-$(cat /src/os/newer-packages/swupdate/version)
	fetch https://github.com/sbabic/libubootenv/archive/refs/tags/v${ubootenv#libubootenv-}.tar.gz $ubootenv.tar.gz
	fetch https://github.com/sbabic/swupdate/archive/refs/tags/${swupdate#swupdate-}.tar.gz $swupdate.tar.gz
	# A Release build, as Buildroot's: with NDEBUG, libubootenv does not print "Environment OK, copy 0" before a value.
	if [ "$(cat /bench/libubootenv.release 2>/dev/null)" != "$ubootenv" ]; then
		find . -maxdepth 1 -type d -name 'libubootenv-[0-9]*' -exec rm -rf {} +; rm -rf libubootenv-build /bench/usr && tar -xzf $ubootenv.tar.gz
		cmake -S $ubootenv -B libubootenv-build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/bench/usr \
			-DCMAKE_INSTALL_LIBDIR=lib >/dev/null
		make -s -C libubootenv-build -j8 install >/dev/null 2>&1 || { echo "libubootenv did not build"; exit 1; }
		echo $ubootenv > /bench/libubootenv.release; rm -f swupdate.config.built
	fi
	# SWUpdate with our configuration, and the libraries Buildroot gives it in our image: OpenSSL, zlib, libconfig,
	# json-c, libubootenv, e2fsprogs; nothing else. Built again when the configuration changes.
	if ! cmp -s /src/os/board/swupdate.config swupdate.config.built || [ ! -x $swupdate/swupdate ]; then
		find . -maxdepth 1 -type d -name 'swupdate-[0-9]*' -exec rm -rf {} +; tar -xzf $swupdate.tar.gz
		cp /src/os/board/swupdate.config $swupdate/.config
		have="HAVE_LUA=n HAVE_LIBARCHIVE=n HAVE_LIBCURL=n HAVE_LIBFDISK=n HAVE_LIBBLKID=n HAVE_LIBGPIOD=n HAVE_LIBMTD=n
			HAVE_LIBUBI=n HAVE_LIBEBGENV=n HAVE_LIBTEGRABOOT_TOOLS=n HAVE_LIBZEROMQ=n HAVE_ZLIB=y HAVE_XZ=n HAVE_ZSTD=n
			HAVE_LZ4=n HAVE_LIBSSL=y HAVE_LIBCRYPTO=y HAVE_LIBSYSTEMD=n HAVE_WOLFSSL=n HAVE_MBEDTLS=n HAVE_GPGME=n
			HAVE_P11KIT=n HAVE_LIBWEBSOCKETS=n HAVE_URIPARSER=n HAVE_ZCK=n HAVE_LIBRSYNC=n HAVE_LIBBTRFS=n
			HAVE_LIBEXT2FS=y HAVE_LIBUBOOTENV=y"
		env $have make -s -C $swupdate olddefconfig >/dev/null
		env $have make -C $swupdate -j8 CONFIG_EXTRA_CFLAGS="-I/bench/usr/include" \
			CONFIG_EXTRA_LDFLAGS="-L/bench/usr/lib -Wl,-rpath,/bench/usr/lib" > swupdate.log 2>&1 \
			|| { tail -n 30 swupdate.log; exit 1; }
		cp /src/os/board/swupdate.config swupdate.config.built
	fi
	# The tools as the image has them: SWUpdate, and libubootenv's fw_printenv and fw_setenv.
	mkdir -p /usr/local/bin
	cp $swupdate/swupdate /usr/local/bin/swupdate
	for t in fw_printenv fw_setenv; do [ -e /bench/usr/bin/$t ] && ln -sf /bench/usr/bin/$t /usr/local/bin/$t; done
	[ -e /usr/local/bin/fw_setenv ] || ln -sf /bench/usr/bin/fw_printenv /usr/local/bin/fw_setenv
	ln -sf /bin/busybox /usr/local/bin/killall
	export LD_LIBRARY_PATH=/bench/usr/lib PATH=/usr/local/bin:$PATH

	w=/tmp/w; rm -rf $w; mkdir -p $w
	cd $w
	ok=0
	check() {  # check WHAT COMMAND...
		what=$1; shift
		# What it said goes to check.out once it has ended, so that the next check may read it.
		if "$@" > $w/check.new 2>&1; then echo "ok    $what"; else echo "FAIL  $what"; sed 's/^/      /' $w/check.new | tail -n 8; ok=1; fi
		mv $w/check.new $w/check.out
	}
	same() { [ "$(sha256sum < "$1")" = "$2" ]; }
	sum() { sha256sum < "$1"; }

	# ---- The things a package is made of ----
	openssl genrsa -out signer.pem 2048 2>/dev/null; openssl pkey -in signer.pem -pubout -out signer.pub
	openssl genrsa -out other.pem 2048 2>/dev/null
	# A root filesystem of ours: its kernel a file of SIZE bytes, so that the boot shows which slot it loaded, and
	# our version. "stock" makes one that holds the stock system's start-up.
	rootfs() {  # rootfs NAME VERSION KERNEL-BYTES [stock]
		rm -rf tree-$1; mkdir -p tree-$1/boot tree-$1/usr/share/coffee tree-$1/usr/bin tree-$1/etc/init.d
		head -c "$3" /dev/zero | tr '\0' 'k' > tree-$1/boot/zImage
		printf '%s\n' "$2" > tree-$1/usr/share/coffee/version
		if [ "${4:-}" = stock ]; then echo '#!/bin/sh' > tree-$1/etc/init.d/S90app; else echo '#!/bin/sh' > tree-$1/usr/bin/coffee-control; fi
		mke2fs -q -F -t ext4 -L rootfs -d tree-$1 rootfs-$1.ext4 12M
	}
	# The failsafe, for the sandbox: mmc is host there.
	sed 's/\bmmc\b/host/g' /src/boot/rollback.cmd > rollback.cmd
	$mkimage -A arm -O linux -T script -C none -d rollback.cmd rollback.scr >/dev/null
	package() {  # package NAME ROOTFS VERSION KEY: a package of ours, made by package.py as on the Mac
		mkdir -p img-$1
		gzip -9 -n -c rootfs-$2.ext4 > img-$1/rootfs.ext4.gz
		cp rollback.scr img-$1/rollback.scr
		printf '%s\n' "$3" > img-$1/version
		python3 -I /src/update/package.py img-$1 $1.swu --key "$4" > /dev/null
	}
	rootfs v1 V00.01-20261201 1001
	rootfs v2 V00.01-20261203 2002
	rootfs v3 V00.01-20261204 3003
	rootfs v0 V00.01-20261101 404
	rootfs stock V01.16-24 1616 stock
	package good v2 V00.01-20261203 signer.pem
	package newer v3 V00.01-20261204 signer.pem
	package old v0 V00.01-20261101 signer.pem
	package foreign v2 V00.01-20261203 other.pem
	# A damaged one: one byte of its root filesystem changed, its manifest and signature as they were.
	cp good.swu damaged.swu
	size=$(wc -c < damaged.swu); printf 'X' | dd of=damaged.swu bs=1 seek=$((size / 2)) conv=notrunc 2>/dev/null

	# ---- The grinder, as files ----
	# Its partitions 4 and 5, U-Boot's environment on the boot partition, the image's key, hardware and version.
	slot() { cp rootfs-$2.ext4 /dev/mmcblk1p$1; truncate -s 16M /dev/mmcblk1p$1; }
	mkdir -p /boot/firmware /etc/swupdate /usr/share/coffee
	printf '/boot/firmware/env.bin 0x0000 0x20000\n' > /etc/fw_env.config
	cp /src/os/board/rootfs-overlay/etc/u-boot-initial-env /src/os/board/rootfs-overlay/etc/hwrevision /etc/
	cp signer.pub /etc/swupdate/public.pem
	# Running: our v1, in slot B, as rcS leaves U-Boot's environment.
	running() {  # running SLOT-PARTITION VERSION
		printf 'console=ttySTM0,115200 root=/dev/mmcblk1p%s rootwait ro\n' "$1" > $w/cmdline
		printf '%s\n' "$2" > /usr/share/coffee/version
	}
	env_fresh() {  # env.bin made anew by U-Boot's mkenvimage, from /etc/u-boot-initial-env, with bootsystem BOOTSYSTEM
		{ cat /etc/u-boot-initial-env; echo "bootsystem=$1"; } | /sandbox/u-boot-2022.04/tools/mkenvimage -s 0x20000 -o /boot/firmware/env.bin -
	}
	export COFFEE_UPDATE_CMDLINE=$w/cmdline COFFEE_UPDATE_RUN=$w/run COFFEE_UPDATE_STAGE=$w/stage COFFEE_UPDATE_REBOOT="touch $w/rebooted"
	update() { busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update "$@"; }
	state() { sed -n 's/.*"state":"\([A-Z_]*\)".*/\1/p' $w/run/state.json 2>/dev/null; }
	# wait_state: the install runs in a process of its own; at most 120 s for it to end.
	wait_state() {
		i=0
		while [ $i -lt 240 ]; do
			case "$(state)" in REBOOT|UPDATE_FAILED|PACKAGE_FAILED|PACKAGE_NO_UPGRADE|UNPACK_ROOTFS_FAILED) [ ! -d $w/run/lock ] && break ;; esac
			sleep 0.5; i=$((i + 1))
		done
		state
	}
	var() { fw_printenv -n "$1" 2>/dev/null; }

	echo "== U-Boot's environment through libubootenv"
	# A damaged env.bin: since libubootenv 0.3.8, fw_printenv reads the initial environment, and fw_setenv, and with it
	# SWUpdate's bootloader handler, refuses to write; U-Boot, which cannot import it either, boots A.
	head -c 131072 /dev/zero > /boot/firmware/env.bin; e=$(sum /boot/firmware/env.bin)
	check "a damaged env.bin is read as the initial environment, ustate 0" sh -c "[ \"\$(fw_printenv -n ustate 2>/dev/null)\" = 0 ]"
	check "and fw_setenv refuses to write it" sh -c "! fw_setenv bootsystem B"
	check "  and leaves it as it was" same /boot/firmware/env.bin "$e"
	slot 4 v1; slot 5 v1; running 5 V00.01-20261201; env_fresh B
	check "a whole one, as U-Boot writes it, is read: ustate 0" sh -c "[ \"\$(fw_printenv -n ustate)\" = 0 ]"
	check "and bootsystem B" sh -c "[ \"\$(fw_printenv -n bootsystem)\" = B ]"
	check "and fw_setenv writes it" sh -c "fw_setenv coffee_probe 1 && [ \"\$(fw_printenv -n coffee_probe)\" = 1 ] && fw_setenv coffee_probe"

	echo "== checks that write nothing"
	a=$(sum /dev/mmcblk1p4); b=$(sum /dev/mmcblk1p5); e=$(sum /boot/firmware/env.bin)
	untouched() { same /dev/mmcblk1p4 "$a" && same /dev/mmcblk1p5 "$b" && same /boot/firmware/env.bin "$e"; }
	check "a package of ours verifies" update check good.swu
	check "one signed by another key is refused" sh -c "! busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update check foreign.swu"
	check "  as corrupt, the stock's words" grep -q '"Package corrupt!"' $w/check.out
	check "a damaged one is refused" sh -c "! busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update check damaged.swu"
	check "an older one is refused" sh -c "! busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update check old.swu"
	check "  as no upgrade, the stock's words" grep -q '"Package is no upgrade!"' $w/check.out
	check "nothing was written: both slots and U-Boot's environment" untouched

	echo "== installs that are refused write nothing"
	cp foreign.swu $w/foreign-copy.swu
	check "another key's package: the install starts" update install $w/foreign-copy.swu
	st=$(wait_state)
	check "  and fails its check" [ "$st" = PACKAGE_FAILED ]
	check "  nothing written" untouched
	cp old.swu $w/old-copy.swu
	update install $w/old-copy.swu > /dev/null
	st=$(wait_state)
	check "a downgrade fails its check" [ "$st" = PACKAGE_NO_UPGRADE ]
	check "  Downgrading is prohibited, the stock's words" grep -q 'Downgrading is prohibited' $w/run/state.json
	check "  nothing written" untouched
	slot 4 stock; a=$(sum /dev/mmcblk1p4)
	cp good.swu $w/good-copy.swu
	check "a slot that holds the stock system is never written: refused at once" sh -c "! busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update install $w/good-copy.swu"
	check "  saying why" grep -q "holds the stock system" $w/check.out
	check "  nothing written" untouched
	printf 'console=ttySTM0 root=/dev/mmcblk1p2 ro\n' > $w/cmdline
	check "a root that is neither slot: refused" sh -c "! busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update install $w/good-copy.swu"
	running 5 V00.01-20261201

	echo "== the data partition"
	mke2fs -q -F -t ext4 -L db p10.img 8M
	mke2fs -q -F -t ext4 -L rootfs p6.img 4M
	data() { busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-data "$@"; }
	check "format, without --yes, says what it would do" sh -c "busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-data format $w/p10.img | grep -q 'would make'"
	check "  and writes nothing" sh -c "[ \"\$(blkid -o value -s LABEL $w/p10.img)\" = db ]"
	check "the stock's db partition is made ours" data format $w/p10.img --yes
	check "  ext4, labelled coffee-data" sh -c "[ \"\$(blkid -o value -s LABEL $w/p10.img)\" = coffee-data ] && [ \"\$(blkid -o value -s TYPE $w/p10.img)\" = ext4 ]"
	check "a partition labelled otherwise is refused" sh -c "! busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-data format $w/p6.img --yes"
	check "  and keeps its label" sh -c "[ \"\$(blkid -o value -s LABEL $w/p6.img)\" = rootfs ]"
	check "a slot is refused, whatever its label" sh -c "! busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-data format /dev/mmcblk1p5 --yes"
	# What the control program keeps there: a database file, put in without mounting.
	printf 'coffee database\n' > coffee.db
	debugfs -w -R "mkdir coffee" p10.img >/dev/null 2>&1; debugfs -w -R "write $w/coffee.db coffee/coffee.db" p10.img >/dev/null 2>&1
	check "the database is on it" sh -c "debugfs -R 'cat coffee/coffee.db' $w/p10.img 2>/dev/null | grep -q 'coffee database'"
	# mount at a boot, its mount a stub that writes down how it was called.
	mkdir -p stubs; printf '#!/bin/sh\necho "mount $*" >> %s/calls\n' $w > stubs/mount; chmod +x stubs/mount
	check "mount: checked, then mounted at /data, its folders made" sh -c "PATH=$w/stubs:\$PATH COFFEE_DATA_DEVICE=$w/p10.img COFFEE_DATA_DIR=$w/data busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-data mount && grep -q 'mount -t ext4 -o noatime $w/p10.img $w/data' $w/calls && [ -d $w/data/coffee ] && [ -d $w/data/update ]"
	data_sum=$(sum p10.img)

	echo "== the web interface's upload, in chunks, as upload_swu.php takes them"
	half=$(( $(wc -c < good.swu) / 2 )); total=$(wc -c < good.swu)
	head -c $half good.swu > part1; tail -c +$((half + 1)) good.swu > part2
	check "prepare" update prepare
	check "  UPLOAD_STARTED" sh -c "[ \"\$(sed -n 's/.*\"state\":\"\\([A-Z_]*\\)\".*/\\1/p' $w/run/state.json)\" = UPLOAD_STARTED ]"
	check "the first chunk, at 0" sh -c "busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update chunk 0 $total < $w/part1 | grep -q '\"requestPos\":$half'"
	percent=$((half * 100 / total))
	check "  UPLOAD_IN_PROGRESS, $percent %" grep -q "\"state\":\"UPLOAD_IN_PROGRESS\",\"progress\":$percent," $w/run/state.json
	check "the same chunk again is skipped" sh -c "busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update chunk 0 $total < $w/part1 | grep -q 'repeated chunk'"
	check "a chunk past the end is refused" sh -c "! busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update chunk $((total + 5)) $total < $w/part2"
	check "the second chunk" sh -c "busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update chunk $half $total < $w/part2 | grep -q '\"requestPos\":$total'"
	check "the upload is the package, byte for byte" cmp $w/stage/update.swu good.swu

	echo "== the panel's manual update: a package staged, its version offered"
	cp good.swu $w/stage-me.swu
	check "stage" update stage $w/stage-me.swu
	check "  its version, from its manifest" grep -q '"version":"V00.01-20261203"' $w/check.out
	check "  the status offers it" sh -c "busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update status | grep -q '\"staged\":\"V00.01-20261203\"'"
	check "  and /run has its version, for the control program" grep -qx V00.01-20261203 $w/run/available.version
	cp foreign.swu $w/stage-foreign.swu
	check "a package signed by another key is not staged" sh -c "! busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update stage $w/stage-foreign.swu"

	echo "== the install: slot A written, B running"
	slot 4 v1; a=$(sum /dev/mmcblk1p4); b=$(sum /dev/mmcblk1p5)
	rm -f $w/rebooted
	check "install-staged starts" update install-staged
	st=$(wait_state)
	check "  it ends in REBOOT" [ "$st" = REBOOT ]
	check "  and reboots" test -e $w/rebooted
	check "slot A holds the new root filesystem" sh -c "cmp -n $(wc -c < rootfs-v2.ext4) rootfs-v2.ext4 /dev/mmcblk1p4"
	check "slot B, running, is as it was" same /dev/mmcblk1p5 "$b"
	check "bootsystem A" sh -c "[ \"\$(fw_printenv -n bootsystem)\" = A ]"
	check "dest_dev, A's partition" sh -c "[ \"\$(fw_printenv -n dest_dev)\" = /dev/mmcblk1p4 ]"
	check "ustate 1, set by SWUpdate: an update to try" sh -c "[ \"\$(fw_printenv -n ustate)\" = 1 ]"
	check "coffee_tries 0" sh -c "[ \"\$(fw_printenv -n coffee_tries)\" = 0 ]"
	check "rollback.scr on the boot partition is the package's" cmp /boot/firmware/rollback.scr rollback.scr
	check "the staged package is gone" sh -c "[ ! -e $w/stage/available.swu ] && [ ! -e $w/stage/installing.swu ] && [ ! -e $w/run/available.version ]"
	check "the data partition is as it was" same p10.img "$data_sum"

	# ---- The boot, in U-Boot's sandbox ----
	# A disk with the grinder's partitions, smaller: 1 boot (FAT), 4 and 5 the slots, 10 the data.
	truncate -s 64M disk.img
	printf 'label: gpt\nstart=2048, size=20480, name=boot\nsize=2048\nsize=2048\nsize=32768, name=rootfs\nsize=32768, name=rootfs\nsize=2048\nsize=2048\nsize=2048\nsize=2048\nsize=16384, name=db\n' | sfdisk -q disk.img
	mkfs.vfat -S 512 --offset 2048 disk.img 10240 >/dev/null
	part=disk.img@@1M
	start() { sfdisk -d disk.img | sed -n "s#^disk.img$1 : start= *\([0-9]*\),.*#\1#p"; }
	to_disk() {  # the files as the grinder would have them, onto the disk
		dd if=/dev/mmcblk1p4 of=disk.img bs=512 seek=$(start 4) conv=notrunc 2>/dev/null
		dd if=/dev/mmcblk1p5 of=disk.img bs=512 seek=$(start 5) conv=notrunc 2>/dev/null
		dd if=p10.img of=disk.img bs=512 seek=$(start 10) conv=notrunc 2>/dev/null
		mcopy -o -i $part /boot/firmware/env.bin ::/env.bin; mcopy -o -i $part /boot/firmware/rollback.scr ::/rollback.scr
	}
	from_disk() { mcopy -o -i $part ::/env.bin /boot/firmware/env.bin; }
	# One boot: the stock boot.scr's lines (the decompiled stock's boot/boot.scr.txt), mmc as host, up to the load of
	# the kernel from the slot it chose; then what it chose and how many bytes the kernel had.
	boot() {
		$uboot_bin -c "host bind 0 $w/disk.img; setenv bootdev 0; setenv loadaddr 0x0; setenv filesize; setenv do_rollback 'setenv rollback true ; fatload host \${bootdev}:1 \${loadaddr} rollback.scr && source'; run do_rollback; test -n \"\${bootsystem}\" || setenv bootsystem A; fatload host \${bootdev}:1 \${loadaddr} /env.bin; env import -c \${loadaddr} \${filesize}; setenv setvars_A 'setenv rootfs_part 4'; setenv setvars_B 'setenv rootfs_part 5'; run setvars_\${bootsystem}; echo booting=\${bootsystem} ustate=\${ustate}; ext4load host \${bootdev}:\${rootfs_part} 0x1000000 /boot/zImage" 2>&1 \
			| tr -d '\r' | grep -E '^(booting=|coffee:|[0-9]+ bytes read)' | tr '\n' ' '
	}
	to_disk
	echo "== boots"
	out=$(boot); echo "      $out"
	check "the first boot tries the update in A" sh -c "echo '$out' | grep -q 'coffee: trying the update in A'"
	check "  and loads A's kernel, the new one" sh -c "echo '$out' | grep -q 'booting=A ustate=1 .*2002 bytes read'"
	from_disk
	running 4 V00.01-20261203
	check "our system, once up, confirms it" update confirm
	check "  ustate 2" sh -c "[ \"\$(fw_printenv -n ustate)\" = 2 ] && [ -z \"\$(fw_printenv -n dest_dev 2>/dev/null)\" ]"
	check "  the state says so" grep -q UPDATE_CONFIRMED $w/run/state.json
	to_disk
	out=$(boot); echo "      $out"
	check "the next boot stays in A, nothing to try" sh -c "echo '$out' | grep -q 'booting=A ustate=2 .*2002 bytes read' && ! echo '$out' | grep -q coffee:"
	from_disk
	check "and its confirm: nothing to test, ustate 0" sh -c "busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update confirm | grep -q 'Nothing to test' && [ \"\$(fw_printenv -n ustate)\" = 0 ]"

	echo "== an update that never starts goes back"
	b=$(sum /dev/mmcblk1p5)
	cp newer.swu $w/newer-copy.swu
	update install $w/newer-copy.swu > /dev/null
	st=$(wait_state)
	check "the newer package installs into B, A running" sh -c "[ $st = REBOOT ] && [ \"\$(fw_printenv -n bootsystem)\" = B ] && [ \"\$(fw_printenv -n ustate)\" = 1 ]"
	check "the data partition is as it was" same p10.img "$data_sum"
	rollback_checks() {
		to_disk
		out1=$(boot); out2=$(boot); out3=$(boot); echo "      $out1| $out2| $out3"
		r=0
		echo "$out1" | grep -q 'coffee: trying the update in B.*booting=B ustate=1 .*3003 bytes read' || { echo "FAIL  the first boot tries B"; r=1; }
		echo "$out2" | grep -q 'coffee: the update in B did not start: back to the other slot.*booting=A ustate=3 .*2002 bytes read' || { echo "FAIL  the second, unconfirmed: back to A"; r=1; }
		echo "$out3" | grep -q 'booting=A ustate=3 .*2002 bytes read' || { echo "FAIL  and A it stays"; r=1; }
		return $r
	}
	if rollback_checks; then echo "ok    the first boot tries B; the second, never confirmed, goes back to A, which stays"; else ok=1; fi
	from_disk
	check "A's confirm finds the rollback, and clears it" sh -c "busybox sh /src/os/board/rootfs-overlay/usr/bin/coffee-update confirm | grep -q Rollback && [ \"\$(fw_printenv -n ustate)\" = 0 ] && grep -q ROLLED_BACK $w/run/state.json"
	check "the data partition is as it was, through all of it" sh -c "dd if=$w/disk.img bs=512 skip=$(start 10) count=16384 2>/dev/null | sha256sum | grep -q \"\$(echo '$data_sum' | cut -d' ' -f1)\""

	echo "== a broken rollback.scr, which never goes back: the rollback checks must fail"
	sed 's/-gt 1/-gt 9/' /src/boot/rollback.cmd | sed 's/\bmmc\b/host/g' > broken.cmd
	$mkimage -A arm -O linux -T script -C none -d broken.cmd /boot/firmware/rollback.scr >/dev/null
	fw_setenv bootsystem B; fw_setenv ustate 1; fw_setenv coffee_tries 0
	if rollback_checks > /dev/null; then echo "FAIL  the broken rollback.scr passed: the checks see nothing"; ok=1; else echo "ok    the broken rollback.scr was caught"; fi
	exit $ok
fi

timeout 1800 docker run --rm -v coffee-uboot-sandbox:/sandbox:ro -v coffee-update-bench:/bench -v "$firmware":/src:ro \
	debian:bookworm-slim sh /src/update/test.sh --inside
