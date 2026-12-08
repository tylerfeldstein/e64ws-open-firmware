#!/bin/sh
# The scale's checks, run by ../test.sh inside its container with the build folder as $1: coffee-scale with --root on
# a made-up tree whose converter is a file of samples at 20 kHz, made by Python: an empty scale with noise as the
# grinder's [live] (sd 25.7 counts), then 18 g put on. Then the cases that must fail.
set -eu
build=$1
tree=/tmp/scale
ok=0
pass() { echo "ok    $1"; }
fail() { echo "FAIL  $1"; ok=1; }
here=$(cd "$(dirname "$0")" && pwd)
. $here/../trees.sh

rm -rf $tree
scale_tree
mkdir -p $tree/dev
python3 -I -c '
import random, struct, sys
random.seed(1)
zero = 29776.0
out = []
for i in range(20000 * 4):                       # 2 s empty, then 18 g, for 2 s
    grams = 0.0 if i < 40000 else 18.0
    out.append(int(round(zero - grams / 0.0777967947720554 + random.gauss(0, 25.7))))
sys.stdout.buffer.write(struct.pack("<%dH" % len(out), *out))
' > "$tree/dev/iio:device1"

$build/coffee-scale --root $tree --config /config.json --seconds 30 --tare > /tmp/out.txt || true
grep -q "^samples = 4000 " /tmp/out.txt && pass "80000 conversions make 4000 values, 20 to each" || fail "samples: $(tail -n 1 /tmp/out.txt)"
[ "$(cat $tree$d/oversampling_ratio)" = 64 ] && pass "64-fold oversampling" || fail "oversampling $(cat $tree$d/oversampling_ratio)"
[ "$(cat $tree/sys/bus/iio/devices/trigger0/sampling_frequency)" = 0 ] && pass "the trigger stopped at the end" || fail "the trigger left at $(cat $tree/sys/bus/iio/devices/trigger0/sampling_frequency)"
grep -q "^tare = " /tmp/out.txt && pass "the tare is taken once it is stable: $(grep '^tare' /tmp/out.txt)" || fail "no tare"
# The line at 1.9 s: empty, and stable; at 3.9 s: 18 g within 0.3, and stable again.
at() { grep "^ *$1 s" /tmp/out.txt | awk '{print $3}'; }
empty=$(at 1.9); full=$(at 3.9)
awk "BEGIN{exit !($empty > -0.3 && $empty < 0.3)}" && pass "empty, after the tare: $empty g" || fail "empty: $empty g"
awk "BEGIN{exit !($full > 17.7 && $full < 18.3)}" && pass "18 g put on reads $full g" || fail "18 g reads $full g"
grep "^ *3.9 s" /tmp/out.txt | grep -q stable && pass "stable again at 3.9 s" || fail "not stable at 3.9 s: $(grep '^ *3.9 s' /tmp/out.txt)"
grep "^ *2.3 s" /tmp/out.txt | grep -q stable && fail "stable while the weight was rising" || pass "not stable while the weight was rising"

# Cases that must fail: a converter that is not there, a calibration that is not one.
mv $tree$d/name $tree$d/name.gone
$build/coffee-scale --root $tree --config /config.json --seconds 1 > /tmp/out.txt && fail "no converter went unseen" || { grep -q "no converter named 48003000.adc:adc@0" /tmp/out.txt && pass "no converter is refused" || fail "no converter: $(cat /tmp/out.txt)"; }
mv $tree$d/name.gone $tree$d/name
made /config.json '{"gbwAdcToWeightC0": 2316.4, "gbwAdcToWeightC1": 0}'
$build/coffee-scale --root $tree --config /config.json --seconds 1 > /tmp/out.txt && fail "a slope of 0 went unseen" || pass "a calibration with a slope of 0 is refused"
exit $ok
