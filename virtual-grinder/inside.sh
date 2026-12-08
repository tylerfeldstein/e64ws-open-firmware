#!/bin/sh
# The virtual grinder, inside its container (run.sh starts it): our programs built from /src, the firmware folder, into
# the cache volume, a made-up board laid out as our kernel shows the grinder's (../programs/trees.sh), with the
# simulators of the disc motor, the grind motor and the radio module, and a load cell fed at 20 kHz (scale.py), and the
# firmware's update with stand-ins for what it calls (tools/). On it, coffee-control and coffee-app, as on the grinder,
# until HOURS are up or the container is stopped.
#
#   sh inside.sh HOURS
#
# The board is made afresh at each start: its database takes the made-up stock's data, as the grinder's did once.
set -eu
hours=$1
seconds=$((hours * 3600))
tree=/virtual
cache=/cache
here=/src/virtual-grinder

. /src/programs/sources.sh
echo "== sources and build"
sources $cache
[ -f $cache/build/CMakeCache.txt ] || configure $cache $cache/build
cmake --build $cache/build -j "$(nproc)" --target coffee-control coffee-app coffee-app-root >/dev/null

echo "== the board"
rm -rf $tree
mkdir -p $tree/run
. /src/programs/trees.sh
adjustment_tree 0
grind_tree
scale_tree
radio_tree
stock_tree
# A made-up serial number, the grinder's, which is the web app's password until another is set (../programs/app/auth.hpp).
python3 -I -c 'import json, sys; p = sys.argv[1]; c = json.load(open(p)); c["grinderSn"] = "4400123456"; json.dump(c, open(p, "w"))' $tree/run/stock-db/HsgConfig.json
: > $tree/dev/watchdog
mkfifo $tree/dev/iio:device1
mkdir -p $tree/boot/firmware  # the key and certificate of HTTPS are made here
echo 0 > $tree/grams
mkdir -p $tree/var/lib/coffee $tree/usr/share/coffee-app
# The update: coffee-update itself, its paths on the board, running in slot B with A the other; U-Boot's environment,
# SWUpdate, debugfs and the reboot are tools/'s stand-ins, first on the PATH.
mkdir -p $tree/usr/bin $tree/usr/share/coffee $tree/proc $tree/data/update $tree/uboot $tree/etc/swupdate
ln -s /src/os/board/rootfs-overlay/usr/bin/coffee-update $tree/usr/bin/coffee-update
cp $cache/build/version $tree/usr/share/coffee/version
echo "console=ttySTM0,115200 root=/dev/mmcblk1p5 rootwait ro booted_system=B" > $tree/proc/cmdline
echo V00.01-20261204 > $tree/other-version  # slot A's, as the grinder's other slot holds the version before
echo B > $tree/uboot/bootsystem
echo 0 > $tree/uboot/ustate
export PATH=$here/tools:$PATH COFFEE_UPDATE_CMDLINE=$tree/proc/cmdline COFFEE_UPDATE_VERSION=$tree/usr/share/coffee/version \
	COFFEE_UPDATE_RUN=$tree/run/coffee-update COFFEE_UPDATE_STAGE=$tree/data/update COFFEE_UPDATE_DATA=$tree/data \
	COFFEE_UPDATE_BOOT=$tree/boot/firmware COFFEE_UPDATE_KEY=$tree/etc/swupdate/public.pem COFFEE_UPDATE_REBOOT=$here/tools/reboot
# The built app, when run.sh was given one: where coffee-app looks for it.
[ -f /ui/index.html ] && ln -s /ui $tree/usr/share/coffee-app/ui

echo "== the simulators"
timeout $seconds python3 -I $here/scale.py $tree $seconds &
timeout $seconds python3 -I /src/programs/adjustment/sim.py $tree &
timeout $seconds python3 -I /src/programs/grind/sim.py $tree &
timeout $seconds python3 -I /src/programs/control/radio-sim.py $tree &
for w in $(seq 1 40); do [ -e $tree/dev/ttySTM1 ] && break; sleep 0.05; done

echo "== the programs"
$cache/build/coffee-control --root $tree --seconds $seconds &
control=$!
for w in $(seq 1 100); do [ -S $tree/run/coffee-control.sock ] && break; sleep 0.1; done
[ -S $tree/run/coffee-control.sock ] || { echo "the control program did not start"; exit 1; }
# coffee-app-root as on the grinder, for the container's own user here, root.
$cache/build/coffee-app-root --root $tree --user root --seconds $seconds --update-tool $tree/usr/bin/coffee-update \
	--reboot $here/tools/reboot-asked --avahi-service "" &
helper=$!
$cache/build/coffee-app --root $tree --http-port 8080 --https-port 8443 --plain-http --seconds $seconds &
app=$!
echo "== ready: the API on port 8080, and with HTTPS on 8443"

# Whichever program ends first ends the virtual grinder; a stop of the container ends them all.
trap 'kill $control $app $helper 2>/dev/null; exit 0' TERM INT
while kill -0 $control 2>/dev/null && kill -0 $app 2>/dev/null; do sleep 1; done
echo "== a program ended"
kill $control $app $helper 2>/dev/null || true
exit 1
