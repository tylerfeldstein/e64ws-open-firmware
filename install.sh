#!/bin/sh
# Puts ours onto a grinder, a step at a time: first tried in slot B beside the stock system, then, once it has
# proven itself, replacing the stock system. A step that writes is yours to approve on your own grinder (--approved),
# and reads back what it wrote. Until the replacement, partitions 4 and 6, the stock system, are never written.
# guide/00-from-stock.md says each step in order.
#
# The steps onto the stock system reach it through reach/stock.py, its web login's flaw. Reads need no approval:
#
#   sh install.sh check           reads only: the grinder's state, the discs' stored distance, and the sums of os/out
#   sh install.sh show <step>     prints the script a step would run on the grinder, and runs nothing
#   sh install.sh report          reads only: our boot's log, the control program's included, the environment, and the discs'
#                                          distance against the one kept before
#
# Those that write to the stock system refuse without --approved, and each reads back what it wrote:
#
#   sh install.sh --approved system     our root filesystem into partition 5, its sum read back, exit 1 when it is not
#                                          the image's; the discs' distance is kept in os/out
#   sh install.sh --approved failsafe  rollback.scr onto partition 1, its sum read back
#   sh install.sh --approved choose-b  bootsystem B and coffee_boots 0 in /env.bin, read back
#   sh install.sh --approved reboot    the reboot into B, refused while the adjustment is driving (its store locked)
#   sh install.sh --approved undo      rollback.scr taken off partition 1, bootsystem A, read back
#
# The replacement (guide/00-from-stock.md, "Phase 2: the replacement"), from ours booted in B, through reach/ours.sh over SSH; each refuses unless ours is
# running in B beside the stock system, and the one before it was done:
#
#   sh install.sh keep            reads only: the stock's settings partition copied to this computer, every file's sum
#                                          compared, into COFFEE_KEEP (~/Documents)/coffee-stock-db-DATE.tar
#   sh install.sh system-a        our root filesystem into partition 4, the stock's slot A, its sum read back
#   sh install.sh data            our programs stopped, the discs back where the stock left them and the watchdog
#                                          fed by BusyBox's daemon; partition 10 made our data partition; the stock's files
#                                          into /data/stock and our database into /data/coffee, their sums read back;
#                                          bootsystem B and coffee_boots 0. Refused unless partition 4 is ours
#   sh install.sh alone           the reboot into ours alone, refused unless the data step was done
#   sh install.sh replaced        reads only: ours alone, its log, its data partition and the discs' distance
#
# The grinder fetches the images from a server on this computer, open only while a step runs. COFFEE_MAC names this
# computer's address on the grinder's network when the one found from the route is wrong; COFFEE_GRINDER the grinder's.
#
# The discs must keep their place. The stock system keeps their distance in /db/lockedDdStore.json and, at its next
# start, carries it forward from the hall counter, which starts at 0 (guide/00-from-stock.md, "What the stock grinder
# is, underneath"). Nothing of ours wakes the adjustment's driver, and this script reads the distance before and after.
set -eu

leaf=$(cd "$(dirname "$0")" && pwd)
out=$leaf/os/out
reach="$leaf/reach"
grinder=${COFFEE_GRINDER:-10.250.250.105}
port=8765

usage() { sed -n '2,41p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }

expected() { awk -v f="$1" '$2 == f { print $1 }' "$out/sha256sums"; }

mac_address() {
	if [ -n "${COFFEE_MAC:-}" ]; then echo "$COFFEE_MAC"; return; fi
	ipconfig getifaddr "$(route -n get "$grinder" | awk '/interface/ { print $2 }')"
}

# The discs' stored distance and the hall counter, as the grinder has them now.
discs='echo "discs = $(tr -d " \n" < /db/lockedDdStore.json)"
for c in /sys/bus/counter/devices/counter*; do
	case $(readlink -f $c) in *44001000.timer*) echo "hall_counter = $(cat $c/count0/count)";; esac
done'

# The same, under ours, where the stock's settings partition is at /run/stock-db.
discs_now=$(printf '%s\n' "$discs" | sed 's|/db/|/run/stock-db/|')

# Ours running in B beside the stock system, the replacement's starting point.
ours_in_b="grep -q 'booted_system=B' /proc/cmdline || { echo 'not running ours in B: stopped'; exit 1; }
blkid | grep -q 'LABEL=\"coffee-data\"' && { echo 'already replaced: stopped'; exit 1; }
grep -q '^/dev/mmcblk1p10 /run/stock-db ' /proc/mounts || { echo 'the stock settings are not at /run/stock-db: stopped'; exit 1; }"

image_bytes() { gunzip -c "$out/rootfs.ext4.gz" | wc -c | tr -d ' '; }

# The script a step runs on the grinder. $1 is the step; the address of this Mac is filled in only where needed.
script() {
	case $1 in
	check) cat <<-'EOF'
		cat /proc/cmdline
		fw_printenv
		grep -E '^/dev/mmcblk1p(1|4|5|6) ' /proc/mounts
		echo "p5.sectors = $(cat /sys/class/block/mmcblk1p5/size)"
		ls -la /boot/firmware
		EOF
		printf '%s\n' "$discs"
		;;
	system) cat <<-EOF
		set -e
		grep -q 'booted_system=A' /proc/cmdline || { echo 'not running system A: stopped'; exit 1; }
		if grep -q '^/dev/mmcblk1p5 ' /proc/mounts; then echo 'partition 5 is mounted: stopped'; exit 1; fi
		wget -q -T 60 -O - http://$(mac_address):$port/rootfs.ext4.gz | gunzip | dd of=/dev/mmcblk1p5 bs=1M conv=fsync 2>&1 | tail -n 1
		sync
		echo "p5.sha256 = \$(head -c $(gunzip -c "$out/rootfs.ext4.gz" | wc -c | tr -d ' ') /dev/mmcblk1p5 | sha256sum | cut -d ' ' -f 1)"
		EOF
		;;
	failsafe) cat <<-EOF
		set -e
		wget -q -T 60 -O /tmp/rollback.scr http://$(mac_address):$port/rollback.scr
		cp /tmp/rollback.scr /boot/firmware/rollback.scr
		rm /tmp/rollback.scr
		sync
		echo "rollback.sha256 = \$(sha256sum /boot/firmware/rollback.scr | cut -d ' ' -f 1)"
		EOF
		;;
	choose-b) cat <<-'EOF'
		set -e
		[ -f /boot/firmware/rollback.scr ] || { echo 'no rollback.scr on partition 1: stopped'; exit 1; }
		fw_setenv bootsystem B
		fw_setenv coffee_boots 0
		fw_printenv
		EOF
		;;
	reboot) cat <<-'EOF'
		tr -d ' \n' < /db/lockedDdStore.json | grep -q '"locked":false' || { echo 'the adjustment store is locked, a drive may be under way: stopped'; exit 1; }
		( sleep 2; reboot ) > /dev/null 2>&1 &
		echo 'rebooting in 2 s'
		EOF
		;;
	report) cat <<-'EOF'
		cat /proc/cmdline
		fw_printenv
		cd /boot/firmware
		ls -la
		for f in coffee-boot.log; do echo "== $f"; cat "$f" 2>&1; done
		echo '== coffee-dmesg.txt, its errors'; grep -i -E 'error|fail|warn' coffee-dmesg.txt 2>&1 | head -n 80
		EOF
		printf '%s\n' "$discs"
		;;
	system-a) cat <<-EOF
		set -e
		$ours_in_b
		if grep -q '^/dev/mmcblk1p4 ' /proc/mounts; then echo 'partition 4 is mounted: stopped'; exit 1; fi
		wget -q -T 60 -O - http://$(mac_address):$port/rootfs.ext4.gz | gunzip | dd of=/dev/mmcblk1p4 bs=1M conv=fsync 2>&1 | tail -n 1
		sync
		echo "p4.sha256 = \$(head -c $(image_bytes) /dev/mmcblk1p4 | sha256sum | cut -d ' ' -f 1)"
		EOF
		;;
	data) cat <<-EOF
		set -e
		$ours_in_b
		[ "\$(head -c $(image_bytes) /dev/mmcblk1p4 | sha256sum | cut -d ' ' -f 1)" = $(expected rootfs.ext4) ] || { echo 'partition 4 is not our image: stopped'; exit 1; }
		[ -n "\$(blkid /dev/mmcblk1p10 | grep 'LABEL="db"')" ] || { echo 'partition 10 is not labelled db: stopped'; exit 1; }
		tr -d ' \n' < /run/stock-db/lockedDdStore.json | grep -q '"locked":false' || { echo 'the stock store of the discs is locked: stopped'; exit 1; }
		# Our programs stopped, the discs back at the stock's distance (coffee-return), and the watchdog fed from here on.
		/usr/bin/coffee-return
		pidof watchdog > /dev/null || watchdog -T 32 -t 5 /dev/watchdog
		echo "watchdog: \$(pidof watchdog)"
		$discs_now
		tr -d ' \n' < /run/stock-db/lockedDdStore.json | grep -q '"locked":false' || { echo 'the stock store of the discs is locked: stopped'; exit 1; }
		# Both kept in memory while partition 10 is made anew, every file's sum taken.
		rm -rf /tmp/stock /tmp/ours
		cp -a /run/stock-db /tmp/stock
		cp -a /var/lib/coffee /tmp/ours
		sums() { ( cd "\$1" && find . -type f -exec sha256sum {} + | sort -k 2 ); }
		sums /tmp/stock > /tmp/stock.sums
		sums /tmp/ours > /tmp/ours.sums
		echo "stock files: \$(wc -l < /tmp/stock.sums), ours: \$(wc -l < /tmp/ours.sums)"
		sums /run/stock-db | cmp - /tmp/stock.sums
		umount /run/stock-db
		/usr/bin/coffee-data format /dev/mmcblk1p10 --yes
		/usr/bin/coffee-data mount
		cp -a /tmp/stock/. /data/stock/
		cp -a /tmp/ours/. /data/coffee/
		sums /data/stock | cmp - /tmp/stock.sums && echo 'stock files: the same'
		sums /data/coffee | cmp - /tmp/ours.sums && echo 'our database: the same'
		sync
		umount /data
		fw_setenv bootsystem B
		fw_setenv coffee_boots 0
		fw_printenv
		blkid /dev/mmcblk1p10
		EOF
		;;
	alone) cat <<-'EOF'
		set -e
		[ -n "$(blkid /dev/mmcblk1p10 | grep 'LABEL="coffee-data"')" ] || { echo 'partition 10 is not our data partition: stopped'; exit 1; }
		pidof coffee-control > /dev/null && { echo 'the control program is running: the data step was not done'; exit 1; }
		fw_printenv bootsystem
		( sleep 2; reboot ) > /dev/null 2>&1 &
		echo 'rebooting in 2 s'
		EOF
		;;
	replaced) cat <<-'EOF'
		cat /proc/cmdline
		fw_printenv
		grep -E ' (/data|/var/lib/coffee|/run/stock-db) ' /proc/mounts
		/usr/bin/coffee-data status
		cat /boot/firmware/coffee-boot.log
		echo "ours = $(tr -d ' \n' < /var/lib/coffee/dd-store.json 2>&1)"
		EOF
		printf '%s\n' "$discs_now"
		;;
	undo) cat <<-'EOF'
		set -e
		rm -f /boot/firmware/rollback.scr
		fw_setenv bootsystem A
		fw_setenv coffee_boots
		sync
		ls -la /boot/firmware
		fw_printenv
		EOF
		;;
	*) usage ;;
	esac
}

# Serves only the two images, from a folder of their own, for as long as the step's script runs.
serving() {
	served=$(mktemp -d)
	cp "$out/rootfs.ext4.gz" "$out/rollback.scr" "$served/"
	timeout 330 python3 -I -m http.server --bind "$(mac_address)" --directory "$served" "$port" > /dev/null 2>&1 &
	server=$!
	trap 'kill $server 2> /dev/null; rm -r "$served"' EXIT
	sleep 1
}

# A step on the stock system: through its web login's flaw, in at most COFFEE_SECONDS (300, at most 300). The grinder
# posts its output back to this computer, at the address the images are served from when COFFEE_MAC names it. A step
# that writes to the stock system goes only with --approved; check and report only read.
run() {
	seconds=${COFFEE_SECONDS:-300}
	[ "$seconds" -le 300 ] || { echo "COFFEE_SECONDS is at most 300" >&2; exit 2; }
	listener=
	[ -n "${COFFEE_MAC:-}" ] && listener="--listener $(mac_address):0"
	python3 -I "$reach/stock.py" ${approved:+--approved} --host "$grinder" --timeout "$seconds" $listener --command "$(script "$1")"
}
# A step on our system, booted in B: over SSH, with your key.
ours() { COFFEE_SECONDS=${COFFEE_SECONDS:-300} sh "$reach/ours.sh" "$(script "$1")"; }

# --approved, wherever it stands among the arguments: you own this grinder and approve what the step writes.
# The steps onto the stock system that write refuse without it; check and report only read, show runs nothing.
approved=
arguments=
for arg; do
	[ "$arg" = --approved ] && approved=1 || arguments="$arguments $arg"
done
[ -n "$arguments" ] || usage
# A step's name is one word: no argument of this script's holds a space.
set -- $arguments
case $1 in
	system | failsafe | choose-b | reboot | undo)
		[ -n "$approved" ] || { echo "'$1' writes to the grinder: pass --approved when you own it and approve it"; exit 2; } ;;
esac

case $1 in
	show) [ $# = 2 ] || usage; script "$2" ;;
	check)
		run check
		echo "== os/out"
		cat "$out/sha256sums"
		;;
	system)
		run check | grep '^discs = ' > "$out/discs-before.txt"
		grep -q '"locked":false' "$out/discs-before.txt" || { echo "the discs' distance could not be read, or its store is locked: stopped"; exit 1; }
		echo "kept: $(cat "$out/discs-before.txt")"
		serving
		run system | tee "$out/system.txt"
		echo "expected p5.sha256 = $(expected rootfs.ext4)"
		# A write cut short leaves a partition that may still boot: it is said here, and choose-b is not to follow.
		grep -qx "p5.sha256 = $(expected rootfs.ext4)" "$out/system.txt" || { echo "PARTITION 5 IS NOT THE IMAGE: do not choose B"; exit 1; }
		;;
	failsafe)
		serving
		run failsafe
		echo "expected rollback.sha256 = $(expected rollback.scr)"
		;;
	report)
		run report | tee "$out/report.txt"
		echo "== the discs"
		echo "before: $(cat "$out/discs-before.txt" 2>/dev/null || echo 'not kept')"
		# The distance read now is the report's last discs line; the boot log of ours, before it, has its own.
		now=$(grep '^discs = ' "$out/report.txt" | tail -n 1)
		echo "now:    $now"
		if [ -n "$now" ] && [ "$now" = "$(cat "$out/discs-before.txt" 2>/dev/null)" ]; then echo "the same"; else echo "NOT THE SAME"; exit 1; fi
		;;
	choose-b | reboot | undo) run "$1" ;;
	keep)
		COFFEE_SECONDS=20 sh "$reach/ours.sh" "$ours_in_b" || exit 1
		kept=${COFFEE_KEEP:-$HOME/Documents}/coffee-stock-db-$(date +%F).tar
		[ ! -e "$kept" ] || { echo "$kept is there already: stopped"; exit 1; }
		COFFEE_SECONDS=60 sh "$reach/ours.sh" 'tar -C /run/stock-db -cf - .' > "$kept"
		there=$(COFFEE_SECONDS=60 sh "$reach/ours.sh" 'cd /run/stock-db && find . -type f -exec sha256sum {} + | sort -k 2')
		unpacked=$(mktemp -d)
		tar -C "$unpacked" -xf "$kept"
		here=$(cd "$unpacked" && find . -type f -exec shasum -a 256 {} + | LC_ALL=C sort -k 2)
		rm -r "$unpacked"
		if [ -n "$there" ] && [ "$there" = "$here" ]; then
			echo "kept: $kept, $(printf '%s\n' "$here" | wc -l | tr -d ' ') files, every sum the same"
		else
			echo "NOT THE SAME: $kept is not the grinder's"; exit 1
		fi
		;;
	system-a)
		serving
		ours system-a | tee "$out/system-a.txt"
		echo "expected p4.sha256 = $(expected rootfs.ext4)"
		grep -qx "p4.sha256 = $(expected rootfs.ext4)" "$out/system-a.txt" || { echo "PARTITION 4 IS NOT THE IMAGE: do not go on"; exit 1; }
		;;
	data | alone | replaced) ours "$1" ;;
	*) usage ;;
esac
