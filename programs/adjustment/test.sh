#!/bin/sh
# The adjustment's checks, run by ../test.sh inside its container with the build folder as $1: coffee-adjust with
# --root on a made-up tree laid out as the hardware map says our kernel shows the adjustment, beside sim.py, a
# made-up motor that turns the counter while the driver is awake and its pin high. Then the cases that must stop:
# a wrong direction line, a pin whose sense is the other way, the counter's reach, a locked store, and the program
# killed in the middle of a pulse, which the watcher must stop.
set -eu
build=$1
here=$(cd "$(dirname "$0")" && pwd)
tree=/tmp/adjust
ok=0
pass() { echo "ok    $1"; }
fail() { echo "FAIL  $1"; ok=1; }

# A fresh made-up board; $1 the count it starts at.
. $here/../trees.sh
board() { rm -rf $tree; mkdir -p $tree; adjustment_tree "$1"; }
count() { adjustment_count; }
signed() { c=$(count); [ "$c" -ge 32768 ] && c=$((c - 65536)); echo $c; }
adjust() { $build/coffee-adjust --root $tree --store $tree/store/lockedDdStore.json "$@"; }
sim() { python3 -I $here/sim.py $tree "$@" & sim=$!; sleep 0.2; }
unsim() { kill $sim 2>/dev/null; wait $sim 2>/dev/null || true; }

echo "-- status"
board 0
adjust status > /tmp/out.txt || true
grep -q "^stored = 68.8 µm$" /tmp/out.txt && pass "the stored distance is 68.8 µm" || fail "stored: $(head -1 /tmp/out.txt)"
grep -q "^distance = 68.8 µm" /tmp/out.txt && pass "at count 0 the distance is the stored one" || fail "distance"
[ "$(cat $tree/sys/class/leds/AGSA_DRV_MODE1/brightness)" = 1 ] && pass "MODE1 high, as the stock sets it" || fail "MODE1"

echo "-- a pulse coarser, then back"
board 0; sim
adjust pulse coarser 20 200 > /tmp/out.txt || true
c=$(signed)
grep -q "stopped by time" /tmp/out.txt && [ "$c" -gt 3 ] && [ "$c" -lt 40 ] && pass "20 ms coarser moved the counter up, to $c" || fail "pulse coarser: $(grep pulse /tmp/out.txt), at $c"
[ "$(cat $tree/sys/class/leds/AGSA_DRV_nSLEEP/brightness)" = 0 ] && [ "$(cat $tree/sys/devices/platform/soc/5c007000.bus/44000000.timer/44000000.timer:pwm/pwm/pwmchip1/pwm3/duty_cycle)" = 0 ] \
	&& pass "after it, the motor off and the driver asleep" || fail "the motor was left on or the driver awake"
adjust to 0 > /tmp/out.txt || true
c=$(signed)
grep -q "^to = there" /tmp/out.txt && [ "$c" -ge -3 ] && [ "$c" -le 3 ] && pass "back to 0, at $c" || fail "to 0: $(grep '^to' /tmp/out.txt), at $c"
grep '^finer\|^coarser' /tmp/out.txt | tail -n 1 | grep -q '^finer' && pass "the last approach was toward finer" || fail "the last approach: $(grep '^finer\|^coarser' /tmp/out.txt | tail -n 1)"
adjust to -40 > /tmp/out.txt || true
adjust to 0 > /tmp/out.txt || true
c=$(signed)
grep '^finer\|^coarser' /tmp/out.txt | tail -n 1 | grep -q '^finer' && [ "$c" -ge -3 ] && [ "$c" -le 3 ] && pass "from below, up past 0 and back down toward finer, at $c" || fail "from below: $(cat /tmp/out.txt)"
unsim

echo "-- cases that must stop"
board 0; sim --phase-reversed
adjust pulse coarser 200 200 > /tmp/out.txt || true
c=$(signed)
grep -q "stopped by wrong way" /tmp/out.txt && [ "$c" -gt -15 ] && pass "a direction line the other way is stopped at once, at $c" || fail "wrong way: $(grep pulse /tmp/out.txt), at $c"
unsim
board 0; sim --runs-at-zero
adjust pulse coarser 50 100 > /tmp/out.txt || true
grep -q "stopped by runs at rest" /tmp/out.txt && pass "a pin whose sense is the other way is stopped before the pulse" || fail "runs at rest: $(grep pulse /tmp/out.txt)"
unsim
board 31800; sim
adjust pulse coarser 500 500 > /tmp/out.txt || true
c=$(signed)
[ "$c" -gt 31800 ] && [ "$c" -le 32000 ] && pass "from 31800, never past the counter's reach of 32000: at $c" || fail "past the reach: at $c"
unsim; board 31995; sim
adjust pulse coarser 500 500 > /tmp/out.txt || true
grep -q "refused: no room within the counter's reach" /tmp/out.txt && pass "at 31995, a pulse further out is refused" || fail "at the edge: $(grep pulse /tmp/out.txt)"
adjust to 32100 > /tmp/out.txt || true
grep -q "refused: the target is past the counter's reach" /tmp/out.txt && pass "a target past the reach is refused" || fail "a target past: $(grep '^to' /tmp/out.txt)"
unsim
board 0
printf '{"ddValue":688,"locked":true}\n' > $tree/store/lockedDdStore.json
adjust status > /tmp/out.txt && fail "a locked store went unseen" || { grep -q "^store = FAILED: locked" /tmp/out.txt && pass "a locked store is refused" || fail "locked: $(cat /tmp/out.txt)"; }

echo "-- the stock's 30 µm swing-back"
# The largest counter a run of `to` reached, from its log's "start -> at stop -> at rest" lines.
highest() { grep '^finer\|^coarser' /tmp/out.txt | awk '{for (i = 2; i <= 6; i += 2) if ($i + 0 > m) m = $i + 0} END {print m + 0}'; }
board 0; sim
adjust to 729 > /tmp/out.txt || true
c=$(signed); h=$(highest)
grep -q "^to = there" /tmp/out.txt && [ "$c" -ge 726 ] && [ "$c" -le 732 ] && pass "to 85 µm (729 counts), 16.2 µm past the stored 68.8: at $c" || fail "to 729: $(cat /tmp/out.txt), at $c"
[ "$h" -ge 2070 ] && [ "$h" -le 2110 ] && grep '^finer\|^coarser' /tmp/out.txt | tail -n 1 | grep -q '^finer' \
	&& pass "by way of the stock's swing position, 30 µm above: up to $h, then down" || fail "the swing-back: up to $h: $(cat /tmp/out.txt)"
adjust to 0 > /tmp/out.txt || true
c=$(signed); h=$(highest)
grep -q "^to = there" /tmp/out.txt && [ "$c" -ge -3 ] && [ "$c" -le 3 ] && [ "$h" -ge 1300 ] \
	&& pass "and back to 0, from 729 below its swing position 1350, by way of it: up to $h, at $c" || fail "back to 0: $(cat /tmp/out.txt)"
unsim

echo "-- the program killed in a pulse: the watcher stops the motor"
board -200; sim
$build/coffee-adjust --root $tree --store $tree/store/lockedDdStore.json pulse coarser 2000 400 > /tmp/out.txt & program=$!
sleep 0.15
kill -9 $program; wait $program 2>/dev/null || true
at_kill=$(signed)
sleep 0.3
after=$(signed)
duty=$(cat $tree/sys/devices/platform/soc/5c007000.bus/44000000.timer/44000000.timer:pwm/pwm/pwmchip1/pwm3/duty_cycle)
[ "$duty" = 0 ] && [ $((after - at_kill)) -le 10 ] && pass "killed at $at_kill, the motor stopped by $after" || fail "after the kill: duty $duty, $at_kill -> $after"
unsim
exit $ok
