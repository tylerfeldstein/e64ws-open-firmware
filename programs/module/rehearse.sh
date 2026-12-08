#!/bin/sh
# The way back rehearsed on the grinder, changing nothing in the module: the Wi-Fi let go of, the module's whole flash
# read into the data partition by coffee-module (which resets it into its own firmware after), then the Wi-Fi brought
# back by coffee-wifi as at a boot. It runs on its own, detached, since the network it is reached by goes away for
# the read (about two and a half minutes): its log is /data/coffee/module/rehearsal.log. If the station has no
# address 10 minutes after the start, it reboots the grinder, which brings everything back as at any boot.
#   sh rehearse.sh /path/to/coffee-module            started under setsid, with its output nowhere
set -u
module=${1:?the coffee-module to use}
dir=/data/coffee/module
mkdir -p "$dir"
exec >> "$dir/rehearsal.log" 2>&1 < /dev/null
echo "=== $(date) rehearsal, coffee-module $(md5sum "$module" | cut -d' ' -f1)"

( sleep 600; echo "=== $(date) no address after 10 minutes: reboot"; reboot ) &
guard=$!

[ -f /run/udhcpc.ethsta0.pid ] && kill "$(cat /run/udhcpc.ethsta0.pid)" 2> /dev/null
ip link set ethsta0 down 2> /dev/null
rmmod esp32_sdio && echo "=== the driver taken away"

"$module" backup "$dir/flash.bin" 2>&1 | tr '\r' '\n' | grep -v "KiB$"
echo "=== coffee-module exit: see above"

echo "=== coffee-wifi"
/usr/bin/coffee-wifi
echo "=== coffee-wifi exit $?"
i=0
while [ $i -lt 60 ]; do
	if ip -4 addr show ethsta0 2> /dev/null | grep -q "inet "; then
		kill "$guard" 2> /dev/null
		echo "=== $(date) the station has its address again: $(ip -4 addr show ethsta0 | sed -n 's/.*inet \([0-9.]*\).*/\1/p')"
		[ -f "$dir/flash.bin" ] && echo "=== backup $(ls -l "$dir/flash.bin" | awk '{print $5}') bytes, md5 $(md5sum "$dir/flash.bin" | cut -d' ' -f1)"
		exit 0
	fi
	sleep 5; i=$((i + 1))
done
echo "=== no address yet: the guard reboots at 10 minutes"
