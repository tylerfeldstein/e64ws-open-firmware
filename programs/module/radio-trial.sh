#!/bin/sh
# coffee-radio-trial: new firmware for the radio module tried on the grinder, and put back by the grinder itself if it
# does not hold, with no network: the module is the grinder's only Wi-Fi, the way in (the hardware map, "The radio
# module"). What it puts back is the module's whole flash as read from it by `coffee-module backup`.
#
#   coffee-radio-trial start FILE MD5     FILE, the app, written at 0x10000, then a reboot; MD5 is the backup's
#   coffee-radio-trial before             rcS, before coffee-wifi: a fourth boot unproven puts the backup back
#   coffee-radio-trial after              rcS, after coffee-wifi: unproven puts the backup back (exit 3: rcS runs
#                                         coffee-wifi again), proven at three boots ends the trial
#   coffee-radio-trial status
#   ROOT=DIR coffee-radio-trial ...       DIR before every path, and nothing run on the module (for test.sh)
#
# Proven: the module's SDIO link carries both its Wi-Fi and its Bluetooth, the station ethsta0 and the Bluetooth
# controller hci0 made by the host driver from what the module says it can do. Only our firmware has Bluetooth: the
# stock module's capabilities have none [firmware]. Whether the network joins is not asked, since a router that is off
# says nothing of the module. A firmware that hangs the module, the driver or the kernel never gets as far as `after`:
# every boot is counted before, and the fourth puts the backup back before the driver is loaded.
# Its log is /data/coffee/module/trial.log; the trial's state is /data/coffee/module/trial, absent when none is on.
# Exit: 0 done or nothing to do, 1 failed, 2 usage, 3 the backup put back by `after`.
set -u
root=${ROOT:-}
dir=$root/data/coffee/module
state=$dir/trial
backup=$dir/flash.bin
log=$dir/trial.log
module=$root/usr/bin/coffee-module
max_boots=3
proofs=3

say() { echo "=== $(date '+%Y-%m-%d %H:%M:%S') $*" >> "$log"; echo "coffee-radio-trial: $*"; }
field() { sed -n "s/^$1=//p" "$state" 2> /dev/null; }
md5() { md5sum "$1" 2> /dev/null | cut -d ' ' -f 1; }

# The backup put back, whole: the driver let go of, every byte written and checked by the chip's MD5, the module reset
# into what it held. Written, the trial is over. Not written, it stays on, its boots at the
# limit, so that the next boot tries again before the driver is loaded.
restore() {
	say "putting the backup back: $1"
	want=$(field backup_md5)
	if [ "$(md5 "$backup")" != "$want" ] || [ -z "$want" ]; then
		say "the backup is not the one the trial started with (MD5 $(md5 "$backup"), wanted $want): nothing written"
		mv "$state" "$state.failed"
		return 1
	fi
	mv "$state" "$state.failed"
	[ -n "$root" ] && { say "ROOT: would write $backup at 0 and run coffee-wifi"; return 0; }
	[ -f /run/udhcpc.ethsta0.pid ] && kill "$(cat /run/udhcpc.ethsta0.pid)" 2> /dev/null
	ip link set ethsta0 down 2> /dev/null
	rmmod esp32_sdio 2> /dev/null
	n=1
	until "$module" write "$backup" 0 2>&1 | tr '\r' '\n' | grep -v 'KiB$' >> "$log"; [ "$(tail -n 2 "$log" | grep -c '^written')" = 1 ]; do
		[ $n -lt 3 ] || {
			sed "s/^boots=.*/boots=$max_boots/" "$state.failed" > "$state" && rm "$state.failed"; sync
			say "the backup could not be written in 3 tries: the next boot tries again"
			return 1
		}
		n=$((n + 1)); say "again, try $n"
	done
	say "the backup is back on the module"
	return 0
}

case ${1:-} in
start)
	[ $# = 3 ] || { echo "usage: coffee-radio-trial start FILE MD5" >&2; exit 2; }
	file=$2
	[ -e "$state" ] && { echo "coffee-radio-trial: a trial is on already ($(cat "$state" | tr '\n' ' '))" >&2; exit 1; }
	[ "$(md5 "$backup")" = "$3" ] || { echo "coffee-radio-trial: $backup is not the backup $3 (it is $(md5 "$backup"))" >&2; exit 1; }
	[ -s "$file" ] && [ "$(od -An -tx1 -N1 "$file" | tr -d ' ')" = e9 ] || { echo "coffee-radio-trial: $file is not an ESP32 app image" >&2; exit 1; }
	mkdir -p "$dir"
	cp "$file" "$dir/trial.bin.part" && mv "$dir/trial.bin.part" "$dir/trial.bin"
	printf 'backup_md5=%s\nfirmware_md5=%s\nboots=0\nproven=0\n' "$3" "$(md5 "$dir/trial.bin")" > "$state.part" && mv "$state.part" "$state"
	sync
	say "started: $(md5 "$dir/trial.bin") over the backup $3; written now, then a reboot"
	[ -n "$root" ] && { say "ROOT: would write it at 0x10000 and reboot"; exit 0; }
	# Detached: the network this was asked over goes away now.
	setsid sh -c "
		[ -f /run/udhcpc.ethsta0.pid ] && kill \$(cat /run/udhcpc.ethsta0.pid) 2> /dev/null
		ip link set ethsta0 down 2> /dev/null
		rmmod esp32_sdio 2> /dev/null
		'$module' write '$dir/trial.bin' 0x10000 2>&1 | tr '\r' '\n' | grep -v 'KiB\$' >> '$log'
		echo \"=== \$(date '+%Y-%m-%d %H:%M:%S') written: a reboot\" >> '$log'
		sync; reboot
	" < /dev/null > /dev/null 2>&1 &
	exit 0
	;;
before)
	[ -e "$state" ] || exit 0
	boots=$(($(field boots) + 1))
	sed -i "s/^boots=.*/boots=$boots/" "$state"; sync
	say "boot $boots of the trial, $(field proven) proven so far"
	if [ "$boots" -gt "$max_boots" ]; then restore "$max_boots boots and the fourth not proven"; exit $?; fi
	exit 0
	;;
after)
	[ -e "$state" ] || exit 0
	i=0
	while [ $i -lt 20 ] && ! { [ -e "$root/sys/class/net/ethsta0" ] && [ -e "$root/sys/class/bluetooth/hci0" ]; }; do
		[ -n "$root" ] && break
		sleep 1; i=$((i + 1))
	done
	if [ -e "$root/sys/class/net/ethsta0" ] && [ -e "$root/sys/class/bluetooth/hci0" ]; then
		proven=$(($(field proven) + 1))
		sed -i "s/^proven=.*/proven=$proven/;s/^boots=.*/boots=0/" "$state"; sync
		say "proven: ethsta0 and hci0 there, $proven of $proofs"
		if [ "$proven" -ge "$proofs" ]; then
			mv "$state" "$state.passed"
			say "the trial passed: the module keeps $(sed -n 's/^firmware_md5=//p' "$state.passed")"
		fi
		exit 0
	fi
	what=""
	[ -e "$root/sys/class/net/ethsta0" ] || what="no ethsta0"
	[ -e "$root/sys/class/bluetooth/hci0" ] || what="$what${what:+, }no hci0"
	restore "$what" && exit 3
	exit 1
	;;
status)
	[ -e "$state" ] && cat "$state" || echo "no trial on"
	ls "$state".* 2> /dev/null
	exit 0
	;;
*)
	echo "usage: coffee-radio-trial start FILE MD5 | before | after | status" >&2
	exit 2
	;;
esac
