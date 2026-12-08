#!/bin/sh
# Runs the boot script, board/rootfs-overlay/etc/init.d/rcS, in a throwaway container under BusyBox's shell, with
# every command that would reach the board a stub that writes down how it was called, and the boot and stock settings
# partitions made-up folders. It checks the order that keeps the grinder safe: the stock system set first, the stored
# distance read at the start and at the end, the stock's host name, the web app started, SSH, mDNS and NTP only
# with a network, and the return to the stock system when the time is up or when there is no network; an update being
# tried confirmed only once the control program's socket is there; our data partition, where the replacement has made
# one, mounted and the database kept on it.
#
#   sh os/test.sh
set -eu

leaf=$(cd "$(dirname "$0")" && pwd)

if [ "${1:-}" = --inside ]; then
	apt-get update -qq >/dev/null && DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends busybox python3-minimal >/dev/null
	ok=0
	check() {  # check <what> <command...>
		what=$1; shift
		if "$@"; then echo "ok    $what"; else echo "FAIL  $what"; ok=1; fi
	}

	# boot <name> <coffee-wifi's exit> [coffee-stay-minutes] [a host key to keep] [ends] [data]: one boot, on a fresh
	# made-up board, in $t. The control program stays up 3 s, or with "ends" ends at once, on its own, exit 1.
	boot() {
		t=/tmp/$1; rm -rf $t; mkdir -p $t/stubs $t/boot $t/stock $t/run
		# With RETURNING set, the programs end as coffee-return stops them for a reboot.
		[ -n "${RETURNING:-}" ] && : > $t/run/coffee-returning
		printf '{"ddValue":688,"locked":false}\n' > $t/stock/lockedDdStore.json
		mkdir -p $t/dt/hde && printf '00:11:22:33\000' > $t/dt/hde/sernr
		[ -n "${3:-}" ] && printf '%s\n' "$3" > $t/boot/coffee-stay-minutes
		[ -n "${4:-}" ] && cp "$4" $t/boot/coffee-ssh-host-key
		for c in mount umount fw_setenv fw_printenv modprobe watchdog dropbear avahi-daemon ntpd hostname sync dmesg reboot; do
			printf '#!/bin/sh\necho "%s $*" >> %s/calls\n' $c $t > $t/stubs/$c
		done
		# The stock's partition 10 labelled db, or with "data" as the replacement leaves it: our data partition.
		p10=db; [ "${6:-}" = data ] && p10=coffee-data
		printf '#!/bin/sh\necho "blkid" >> %s/calls\necho "/dev/mmcblk1p1: LABEL=\\"boot\\""\necho "/dev/mmcblk1p10: LABEL=\\"%s\\""\n' $t $p10 > $t/stubs/blkid
		# Sleeps are a second at most, and are written down: the time it stays up is read from them.
		printf '#!/bin/sh\necho "sleep $*" >> %s/calls\nbusybox sleep $(( $1 > 1 ? 1 : $1 ))\n' $t > $t/stubs/sleep
		# BusyBox's usleep, which Debian's BusyBox does not link as a command of its own.
		printf '#!/bin/sh\nexec busybox usleep "$@"\n' > $t/stubs/usleep
		# The control program's socket is there while it runs, as the real one's is.
		if [ "${5:-}" = ends ]; then
			printf '#!/bin/sh\necho "coffee-control $*" >> %s/calls\nexit 1\n' $t > $t/stubs/coffee-control
		else
			printf '#!/bin/sh\necho "coffee-control $*" >> %s/calls\nexec python3 -c "import socket, time; s = socket.socket(socket.AF_UNIX); s.bind(\\"%s/run/coffee-control.sock\\"); time.sleep(3)"\n' $t $t > $t/stubs/coffee-control
		fi
		# The data partition mounts, or with DATA_FAILS set does not.
		printf '#!/bin/sh\necho "coffee-data $*" >> %s/calls\nexit %s\n' $t "${DATA_FAILS:+1}" > $t/stubs/coffee-data
		printf '#!/bin/sh\necho "coffee-update $*" >> %s/calls\necho "{\\"ok\\":true,\\"message\\":\\"Nothing to test\\"}"\n' $t > $t/stubs/coffee-update
		printf '#!/bin/sh\necho "coffee-return $*" >> %s/calls\n: > %s/run/coffee-returning\n' $t $t > $t/stubs/coffee-return
		printf '#!/bin/sh\necho "coffee-adjust $*" >> %s/calls\n' $t > $t/stubs/coffee-adjust
		printf '#!/bin/sh\necho "coffee-logs $*" >> %s/calls\n' $t > $t/stubs/coffee-logs
		printf '#!/bin/sh\necho "coffee-wifi $*" >> %s/calls\necho "address = 10.0.0.2 (DHCP)"\nexit %s\n' $t "$2" > $t/stubs/coffee-wifi
		printf '#!/bin/sh\necho "coffee-ares $*" >> %s/calls\n' $t > $t/stubs/coffee-ares
		printf '#!/bin/sh\necho "coffee-bookoo $*" >> %s/calls\n' $t > $t/stubs/coffee-bookoo
		# coffee-radio-trial: `after` exits RADIO_TRIAL_AFTER, 3 when it put the module's backup back.
		printf '#!/bin/sh\necho "coffee-radio-trial $*" >> %s/calls\n[ "$1" = after ] && exit %s\nexit 0\n' $t "${RADIO_TRIAL_AFTER:-0}" > $t/stubs/coffee-radio-trial
		printf '#!/bin/sh\necho "dropbearkey $*" >> %s/calls\ncase "$*" in -y*) echo "Fingerprint: made-up";; *) echo key > "$4";; esac\n' $t > $t/stubs/dropbearkey
		# setpriv as it is called, then the program it starts, its last word: the container has none of the grinder's
		# users (board/users.table), which the checks read from how it was called.
		printf '#!/bin/sh\necho "setpriv $*" >> %s/calls\nfor a; do last=$a; done\nexec "$last"\n' $t > $t/stubs/setpriv
		chmod +x $t/stubs/*
		# The script as it is, its paths moved onto the made-up board.
		sed -e "s#^export PATH=.*#export PATH=$t/stubs:/usr/bin:/bin#" -e "s#/usr/bin/coffee-#coffee-#g" -e "s#/usr/bin/setpriv #setpriv #g" \
			-e "s#/boot/firmware#$t/boot#g" -e "s#/run/stock-db#$t/stock#g" -e "s#/data/stock#$t/stock#g" -e "s#/run/dropbear.pid#$t/run/dropbear.pid#g" -e "s#/run/ntpd.pid#$t/run/ntpd.pid#g" -e "s#/run/coffee-#$t/run/coffee-#g" \
			-e "s#/sys/firmware/devicetree/base#$t/dt#g" \
			-e "s#^mkdir -p /dev/pts.*##" /src/board/rootfs-overlay/etc/init.d/rcS > $t/rcS
		timeout 30 busybox sh $t/rcS
		# The return to the stock system runs in the background: wait, at most 10 s, for its reboot.
		for i in 1 2 3 4 5 6 7 8 9 10; do grep -q '^reboot' $t/calls && break; busybox sleep 1; done
	}
	first() { [ "$(grep -v '^blkid\|^mount\|^umount' $t/calls | head -n 1)" = "$1" ]; }
	has() { grep -qF -- "$2" $t/$1; }
	lacks() { ! grep -qF -- "$2" $t/$1; }
	count() { [ "$(grep -cF -- "$3" $t/$2)" = "$1" ]; }

	echo "== a network: it stays up, then returns"
	boot network 0
	check "the stock system is set before anything else" first "fw_setenv bootsystem A"
	check "the boot count is cleared" has calls "fw_setenv coffee_boots 0"
	check "the stock settings are mounted read-only, by label" has calls "mount -t ext4 -o ro,noload /dev/mmcblk1p10"
	check "our root filesystem is made writable, for the database" has calls "mount -o remount,rw /"
	check "and only ours: nothing of the stock's is mounted writable" sh -c "! grep '^mount' $t/calls | grep -v 'remount,rw /\$' | grep -q 'rw'"
	check "the control program is started after it" sh -c "grep -n '^mount -o remount\\|^coffee-control' $t/calls | cut -d: -f2 | cut -d' ' -f1 | tr '\\n' ' ' | grep -q '^mount coffee-control'"
	check "the control program is started" has calls "coffee-control"
	check "while it runs, no watchdog daemon is started beside it" lacks calls "watchdog -T 32"
	check "it stays 30 minutes when nothing says otherwise" has calls "sleep 1800"
	check "a host key is made" has calls "dropbearkey -t ed25519 -f $t/boot/coffee-ssh-host-key"
	check "SSH refuses passwords" has calls "dropbear -r $t/boot/coffee-ssh-host-key -s -p 22"
	check "the host name is e64ws- and the board's serial number" has calls "hostname e64ws-00112233"
	check "mDNS is started with the network" has calls "avahi-daemon -D"
	check "the clock is set by NTP once the network is up" has calls "ntpd -g -u ntp:ntp -p $t/run/ntpd.pid"
	check "the web app is started" has boot/coffee-boot.log "=== coffee-app started"
	check "  as its own user, coffee-app, never root" has calls "setpriv --reuid=coffee-app --regid=coffee-app --init-groups --no-new-privs"
	check "what the web app said goes into the log" has boot/coffee-boot.log "=== coffee-app said"
	check "the stored distance is read at the start and at the end" count 2 boot/coffee-boot.log 'discs = {"ddValue":688,"locked":false}'
	check "it says why it returns" has boot/coffee-boot.log "=== back to the stock system: 30 minutes are up"
	check "it returns with a reboot" has calls "reboot -f"
	check "the control program is stopped and the discs go back before the reboot" sh -c "grep -n '^coffee-return\\|^reboot' $t/calls | cut -d: -f2 | tr '\\n' ' ' | grep -q '^coffee-return *reboot'"
	check "what the control program said goes into the log" has boot/coffee-boot.log "=== coffee-control said"
	check "the reboot comes after the boot partition is let go" sh -c "grep -n '^umount\|^reboot' $t/calls | tail -n 2 | cut -d: -f2 | tr '\n' ' ' | grep -q '^umount.*reboot'"
	check "no data partition of ours: none is mounted, the database stays on the root filesystem" sh -c "! grep -q '^coffee-data' $t/calls && grep -qx 'coffee-control ' $t/calls"
	confirmed() { i=0; while [ $i -lt 5 ]; do grep -qx 'coffee-update confirm' $t/calls && return 0; busybox sleep 1; i=$((i + 1)); done; return 1; }
	check "once the control program's socket is there, an update being tried is confirmed" confirmed
	check "  and what it said goes into the log" has boot/coffee-boot.log '=== coffee-update confirm: {"ok":true'

	echo "== alone, our data partition as the replacement leaves it"
	boot alone 0 "" "" "" data
	check "the stock system is not set for the next reset" lacks calls "fw_setenv bootsystem A"
	check "it is checked and mounted" has calls "coffee-data mount"
	check "our files seen where the programs keep them" has calls "mount --bind /data/coffee /var/lib/coffee"
	check "the stock's files carried over seen read-only where they read them" has calls "mount -o remount,bind,ro $t/stock"
	check "the control program keeps the discs' distance, its traces on the data partition" has calls "coffee-control --keeps-distance --traces /data/log/grinds"
	check "the stock's settings partition is not looked for, nor the root filesystem made writable" sh -c "! grep -q '^mount -t ext4 -o ro,noload\|^mount -o remount,rw' $t/calls"
	check "the stored distance is read at the start" count 1 boot/coffee-boot.log 'discs = {"ddValue":688,"locked":false}'
	check "started well: the update confirmed, then coffee_boots 0" sh -c "grep -n '' $t/calls | grep -A99 'coffee-update confirm' | grep -q 'fw_setenv coffee_boots 0'"
	check "it never returns: no time to stay, no reboot" sh -c "! grep -q '^reboot\|^sleep 1800' $t/calls"
	check "the network's services all the same" has calls "ntpd -g -u ntp:ntp"
	check "the last boot's logs are kept, before a program starts" sh -c "grep '^coffee-logs boot\\|^coffee-control' $t/calls | head -n 1 | grep -q '^coffee-logs boot'"
	echo "== alone, the control program ends: started again, at most 5 times, the discs left where they are"
	boot alone-ends 0 "" "" ends data
	check "started 5 times" count 5 calls "coffee-control --keeps-distance"
	check "then the daemon feeds the watchdog" has calls "watchdog -T 32 -t 5 /dev/watchdog"
	check "the logs are copied each time it ends" count 5 calls "coffee-logs save coffee-control ended, exit 1"
	echo "== alone, a program ends: the logs copied; stopped for a reboot: not"
	# The screen program, which is not here, ends once the control program's socket is there: wait for it, 5 s at most.
	ended() { i=0; while [ $i -lt 10 ]; do grep -q '=== coffee-screen exit' $t/run/coffee-screen.log 2> /dev/null && return 0; busybox sleep 0.5; i=$((i + 1)); done; return 1; }
	boot alone-screen 0 "" "" "" data
	check "the screen program ended" ended
	check "  and the logs were copied for it" count 1 calls "coffee-logs save coffee-screen ended"
	RETURNING=yes boot alone-returning 0 "" "" "" data
	check "the screen program ended, stopped for a reboot" ended
	check "  and the logs were not copied for it" lacks calls "coffee-logs save coffee-screen ended"
	check "the discs are not driven back" lacks calls "coffee-adjust"
	echo "== alone with no network: it goes on"
	boot alone-none 1 "" "" "" data
	check "no return to the stock system" lacks calls "reboot"
	check "the control program runs" has calls "coffee-control --keeps-distance"
	echo "== alone, the data partition does not mount: no control program, the network and SSH all the same"
	DATA_FAILS=yes boot alone-nodata 0 "" "" "" data
	check "the control program is not started" lacks calls "coffee-control"
	check "the daemon feeds the watchdog" has calls "watchdog -T 32 -t 5 /dev/watchdog"
	check "SSH is there to mend it" has calls "dropbear -r"
	check "it says why" has boot/coffee-boot.log "our data partition did not mount: no control program"

	echo "== a second boot: the host key is kept; the time it stays up"
	keep=$t/boot/coffee-ssh-host-key
	boot again 0 "" "$keep"
	check "the kept host key is used, not made again" lacks calls "dropbearkey -t"
	check "the kept host key is the one served" has calls "dropbear -r $t/boot/coffee-ssh-host-key -s -p 22"
	boot five 0 5
	check "a stay of 5 minutes is taken" has calls "sleep 300"
	boot many 0 999
	check "a stay of 999 minutes is refused for 30" has calls "sleep 1800"

	echo "== the control program ends on its own: the discs back, and the daemon feeds the watchdog"
	boot ends 0 "" "" ends
	busybox sleep 1
	check "it says how it ended" has run/coffee-control.log "=== coffee-control exit 1"
	check "the discs go back to 0" has calls "coffee-adjust to 0"
	check "the watchdog daemon takes over" has calls "watchdog -T 32 -t 5 /dev/watchdog"
	check "the stock system is still set first" first "fw_setenv bootsystem A"
	check "no socket, so no confirm: an update being tried would go back at the next boot" lacks calls "coffee-update confirm"
	check "the ARES link is started after coffee-wifi" sh -c "grep '^coffee-wifi\\|^coffee-ares' $t/calls | cut -d' ' -f1 | tr '\\n' ' ' | grep -q 'coffee-wifi coffee-ares'"
	check "  as its own user, coffee-ares, never root" has calls "setpriv --reuid=coffee-ares --regid=coffee-ares --init-groups --no-new-privs"
	check "  and what it said goes into the log at the return" has boot/coffee-boot.log "=== coffee-ares said"
	check "the Bookoo scale's program is started after coffee-wifi" sh -c "grep '^coffee-wifi\\|^coffee-bookoo' $t/calls | cut -d' ' -f1 | tr '\\n' ' ' | grep -q 'coffee-wifi coffee-bookoo'"
	check "  as its own user, coffee-bookoo, never root" has calls "setpriv --reuid=coffee-bookoo --regid=coffee-bookoo --init-groups --no-new-privs"
	check "  and what it said goes into the log at the return" has boot/coffee-boot.log "=== coffee-bookoo said"
	check "the radio's trial is asked before coffee-wifi and after" sh -c "grep '^coffee-radio-trial\\|^coffee-wifi' $t/calls | cut -d' ' -f1,2 | tr '\\n' ' ' | grep -q '^coffee-radio-trial before coffee-wifi  *coffee-radio-trial after \$'"

	echo "== the radio's backup put back by the trial: coffee-wifi again, on it"
	RADIO_TRIAL_AFTER=3 boot restored 1 "" "" "" data
	check "coffee-wifi runs a second time" count 2 calls "coffee-wifi"
	check "  and the log says it is on the backup" has boot/coffee-boot.log "=== coffee-wifi, on the module's backup"

	echo "== no network: no SSH, and back at once"
	boot none 1
	check "SSH is not started" lacks calls "dropbear"
	check "mDNS is not started" lacks calls "avahi-daemon"
	check "nor ntpd" lacks calls "ntpd"
	check "it says why it returns" has boot/coffee-boot.log "=== back to the stock system: no network, so no way in"
	check "it returns with a reboot" has calls "reboot -f"
	check "the stock system was set first all the same" first "fw_setenv bootsystem A"

	echo "== coffee-logs: the logs copied from memory onto the data partition"
	l=/tmp/logs; rm -rf $l; mkdir -p $l/run $l/data/log
	logs() { COFFEE_LOGS_RUN=$l/run COFFEE_LOGS_DIR=$l/data/log/system sh /src/board/rootfs-overlay/usr/bin/coffee-logs "$@"; }
	echo "a line" > $l/run/coffee-control.log; echo "another" > $l/run/coffee-app.log
	logs boot
	check "a boot makes this boot's folder" test -d $l/data/log/system/current
	logs save "the network is gone"
	check "a copy has every program's log" sh -c "cmp -s $l/run/coffee-control.log $l/data/log/system/current/coffee-control.log && cmp -s $l/run/coffee-app.log $l/data/log/system/current/coffee-app.log"
	check "  the kernel's" test -f $l/data/log/system/current/kernel.log
	check "  and why it was made" has ../logs/data/log/system/current/saved.txt ": the network is gone"
	before=$(find $l | sort | xargs ls -ld | md5sum); logs show > /dev/null; after=$(find $l | sort | xargs ls -ld | md5sum)
	check "show writes nothing" [ "$before" = "$after" ]
	logs hourly
	check "the hour's copy is not made when nothing was said" count 1 ../logs/data/log/system/current/saved.txt ":"
	echo "more" >> $l/run/coffee-control.log
	logs hourly
	check "  and is when something was" count 2 ../logs/data/log/system/current/saved.txt ":"
	logs boot
	check "the next boot keeps this one's as previous" has ../logs/data/log/system/previous/saved.txt ": the network is gone"
	check "  and starts afresh" sh -c "[ ! -e $l/data/log/system/current/saved.txt ]"
	if logs save > /dev/null 2>&1; then refused=no; else refused=yes; fi
	check "a save needs a reason" [ $refused = yes ]
	rm -rf $l/data/log
	logs save "no partition"
	check "without our data partition it writes nothing" sh -c "[ ! -e $l/data/log ]"

	echo "== BusyBox has what our scripts call beyond Buildroot's configuration of it"
	applets() {  # applets <fragment>: each command of our scripts' that only the fragment gives BusyBox, there
		for c in timeout; do
			grep -qE "(^|[^a-z_-])$c " /src/board/rootfs-overlay/usr/bin/coffee-update /src/board/rootfs-overlay/usr/bin/coffee-data || continue
			grep -qx "CONFIG_$(echo $c | tr a-z A-Z)=y" "$1" || return 1
		done
	}
	check "timeout, which coffee-update and coffee-data call, is in BusyBox" applets /src/board/busybox.fragment
	echo "== a case that must fail: a fragment without timeout"
	: > /tmp/empty.fragment
	if applets /tmp/empty.fragment; then echo "FAIL  a BusyBox without timeout passed"; ok=1; else echo "ok    a BusyBox without timeout is seen"; fi
	echo "== a case that must fail: a check that the stock system comes first sees a script that sets it late"
	t=/tmp/network
	sed -i '0,/^fw_setenv bootsystem A/s//modprobe late/' $t/calls
	if first "fw_setenv bootsystem A"; then echo "FAIL  a late setting went unseen"; ok=1; else echo "ok    a late setting is seen"; fi
	echo "== a case that must fail: the hour's check, on a log that changed"
	mkdir -p $l/data/log; logs boot; logs save "first"; echo "said" >> $l/run/coffee-app.log; logs hourly
	if [ "$(grep -c ': first' $l/data/log/system/current/saved.txt)" = 1 ] && [ "$(wc -l < $l/data/log/system/current/saved.txt)" = 1 ]; then echo "FAIL  a changed log went uncopied"; ok=1; else echo "ok    a changed log is copied"; fi
	echo "== a case that must fail: the data partition's check, on a boot without one"
	if has calls "coffee-data mount"; then echo "FAIL  a boot without a data partition passed"; ok=1; else echo "ok    a boot without one is seen"; fi
	exit $ok
fi

timeout 300 docker run --rm -v "$leaf":/src:ro debian:trixie-slim sh /src/test.sh --inside
