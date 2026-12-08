#!/bin/sh
# The bring-up program's checks, run by ../test.sh inside its container with the build folder as $1: coffee-bringup
# with --root on a made-up tree laid out as ../../research/hardware.md says our kernel shows the grinder, so it touches
# nothing. Then cases that must fail: the adjustment's driver awake, the discs moved, no load cell converter.
set -eu
build=$1
tree=/tmp/tree
made() { mkdir -p "$(dirname "$tree$1")"; printf '%s\n' "$2" > "$tree$1"; }
made /sys/bus/iio/devices/iio:device3/name "48003000.adc:adc@0"
made /sys/bus/iio/devices/iio:device3/in_voltage1-voltage1_raw 29519
made /sys/bus/iio/devices/iio:device3/in_voltage-voltage_scale 0.076293945
made /sys/bus/iio/devices/iio:device7/name "48003000.adc:adc@100"
made /sys/bus/iio/devices/iio:device7/in_voltage_scale 0.038146972
for c in 2 9 10 12; do made /sys/bus/iio/devices/iio:device7/in_voltage${c}_raw $((c * 1000)); done
made /sys/bus/iio/devices/trigger0/name tim3_trgo
made /sys/bus/iio/devices/trigger1/name tim6_trgo
made /sys/class/input/event1/device/name gpio-keys
made /sys/class/input/event0/device/name "rotary-encoder"
made /dev/input/event1 ""
soc=/sys/devices/platform/soc/44001000.timer/44001000.timer:counter/counter2
made $soc/count0/function_available "quadrature x2 b"
made $soc/count0/function "increase"
made $soc/count0/enable 0
made $soc/count0/count 3
mkdir -p $tree/sys/bus/counter/devices && ln -s ../../../devices/platform/soc/44001000.timer/44001000.timer:counter/counter2 $tree/sys/bus/counter/devices/counter2
made /proc/cmdline "root=/dev/mmcblk1p5 booted_system=B"
mkdir -p $tree/boot/firmware
# A 16-bit framebuffer, as our kernel gives it [live]: 320 x 480, RGB565, a file standing for /dev/fb0.
made /sys/class/graphics/fb0/name stmdrmfb
made /sys/class/graphics/fb0/virtual_size 320,480
made /sys/class/graphics/fb0/bits_per_pixel 16
made /sys/class/graphics/fb0/stride 640
head -c 307200 /dev/zero > $tree/dev/fb0
for l in AGSA_DRV_nSLEEP AGSA_DRV_PHASE AGSA_DRV_MODE1 AGSA_DRV_MODE2; do made /sys/class/leds/$l/brightness 0; done
$build/coffee-bringup --root $tree --report /boot/firmware/coffee-bringup.txt >/dev/null || true
report=$tree/boot/firmware/coffee-bringup.txt
ok=0
check() { if grep -qF -- "$1" "$report"; then echo "ok    $1"; else echo "FAIL  $1"; ok=1; fi; }
check "device = /sys/bus/iio/devices/iio:device3"
check "counts.mean = 29519.0"
check "grams.with_stock_pair = 19.99"
check "device = /sys/bus/iio/devices/iio:device7"
check "disc_sensor.counts = 9000.0"
check "iio_triggers = tim3_trgo tim6_trgo"
check "function = quadrature x2 b"
check "gpio-keys.device = /dev/input/event1"
check "gpio-keys.state = FAILED"
check "knob.device = /dev/input/event0"
check "AGSA_DRV_nSLEEP = 0"
check "counts_moved = 0 (45 counts a micrometre)"
check "[end]"
pixel() { od -An -tx1 -j $(( $2 * 640 + $1 * 2 )) -N 2 $tree/dev/fb0 | tr -d ' '; }
for want in "0 0 ffff the-white-frame" "20 20 0000 the-black-square" "100 100 e0ff the-yellow-bar" "100 300 00f8 the-red-bar"; do
	set -- $want
	if [ "$(pixel $1 $2)" = "$3" ]; then echo "ok    pixel $1,$2 is $4"; else echo "FAIL  pixel $1,$2 is $(pixel $1 $2), not $4 ($3)"; ok=1; fi
done
grep -q '^function = quadrature x2 b' "$report" && [ "$(cat $tree$soc/count0/enable)" = 1 ] || { echo "FAIL  the counter was not set up"; ok=1; }
# Cases that must fail: the adjustment's driver awake, and the discs moved while the program ran.
echo 1 > $tree/sys/class/leds/AGSA_DRV_nSLEEP/brightness
( sleep 1; echo 50 > $tree$soc/count0/count ) &
$build/coffee-bringup --root $tree --report /boot/firmware/coffee-bringup.txt --seconds 2 >/dev/null || true
wait
if grep -qF "driver = FAILED: awake" "$report"; then echo "ok    an awake adjustment driver is reported"; else echo "FAIL  an awake adjustment driver went unseen"; ok=1; fi
if grep -qF "discs = FAILED: the hall counter moved" "$report"; then echo "ok    discs that moved are reported"; else echo "FAIL  discs that moved went unseen"; ok=1; fi
echo 0 > $tree/sys/class/leds/AGSA_DRV_nSLEEP/brightness
# The case that must fail: no load cell converter.
rm -r $tree/sys/bus/iio/devices/iio:device3
$build/coffee-bringup --root $tree --report /boot/firmware/coffee-bringup.txt >/dev/null || true
if grep -qF "adc@0 = FAILED: no converter named 48003000.adc:adc@0" "$report"; then echo "ok    a missing load cell converter is reported"; else echo "FAIL  a missing load cell converter went unseen"; ok=1; fi
exit $ok
