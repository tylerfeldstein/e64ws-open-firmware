#!/bin/sh
# The grind motor's checks, run by ../test.sh inside its container with the build folder as $1: coffee-grind with
# --root on a made-up tree whose dev/mem is a file, beside sim.py, a made-up TIM2 that counts and logs each change of
# the motor's pin. A run of 1 s, runs refused, a signal, and the program killed or frozen in the middle of a run,
# which the pulse itself must end. Then a timer whose clock is off, and no counter.
set -eu
build=$1
here=$(cd "$(dirname "$0")" && pwd)
tree=/tmp/grind
ok=0
pass() { echo "ok    $1"; }
fail() { echo "FAIL  $1"; ok=1; }

. $here/../trees.sh
board() { rm -rf $tree; mkdir -p $tree; grind_tree; }
sim() { python3 -I $here/sim.py $tree "$@" & sim=$!; sleep 0.3; }
unsim() { kill $sim 2>/dev/null; wait $sim 2>/dev/null || true; }
grind() { $build/coffee-grind --root $tree "$@"; }
now() { python3 -I -c 'import time; print("%.4f" % time.monotonic())'; }
ons() { grep -c '^on' $tree/motor.log || true; }
# Seconds the pin was high, in all.
high() { awk '$1=="on"{t=$2} $1=="off"{s+=$2-t} END{printf "%.3f", s+0}' $tree/motor.log; }
# When the pin last went low: the simulator writes it a moment after, so wait for it, a second at most.
off_at() {
	for _ in $(seq 20); do [ "$(awk '$1=="on"{n=1} $1=="off"{n=0} END{print n+0}' $tree/motor.log)" = 0 ] && grep -q '^off' $tree/motor.log && break; sleep 0.05; done
	awk '$1=="off"{t=$2} END{print t}' $tree/motor.log
}
within() { awk "BEGIN{exit !($1 >= $2 && $1 <= $3)}"; }

echo "-- status"
board
# A count left over, as TIM2's counter driver leaves one on the grinder [live].
printf '\064\022\000\000' | dd of=$tree/dev/mem bs=1 seek=$((0x40000024)) conv=notrunc 2>/dev/null
sim
grind status > /tmp/out.txt || true
grep -q "^PSC = 0x000000d1" /tmp/out.txt && pass "the prescaler is the vendor's 0xd1" || fail "status: $(cat /tmp/out.txt)"
[ "$(cat $tree$counter/count0/enable)" = 1 ] && pass "TIM2's counter is enabled, which holds its clock" || fail "the counter is not enabled"
[ "$(ons)" = 0 ] && pass "status leaves the motor off" || fail "status ran the motor"
grep -q "^CNT = 0x00000000" /tmp/out.txt && pass "no run yet: the count is 0" || fail "the count before any run: $(grep CNT /tmp/out.txt)"

echo "-- a run"
grind run 1 > /tmp/out.txt && pass "a run of 1 s ends done" || fail "run 1: $(tail -n 3 /tmp/out.txt)"
h=$(high)
within "$h" 0.95 1.06 && pass "the pin was high for $h s" || fail "the pin was high for $h s, not 1"
[ "$(ons)" = 1 ] && pass "one start, one stop" || fail "$(ons) starts: $(cat $tree/motor.log)"
grep -q "^CCER = 0x00000000" /tmp/out.txt && grep -q "^CR1 = 0x00000000" /tmp/out.txt && pass "at the end the channel is off and the timer stopped" || fail "after a run: $(cat /tmp/out.txt)"

echo "-- runs refused"
for s in 0 -1 131 abc; do
	grind run "$s" > /tmp/out.txt 2>&1 && fail "a run of $s went" || pass "a run of $s is refused"
done
[ "$(ons)" = 1 ] && pass "none of them ran the motor" || fail "a refused run ran the motor"
unsim

echo "-- a run's end moved, as a grind by weight moves it"
board; sim
grind run 1 --end-at 1.5 0.3 > /tmp/out.txt && pass "a run of 1 s moved early to 1.5 s ends done" || fail "moved early: $(tail -n 3 /tmp/out.txt)"
h=$(high)
within "$h" 1.45 1.56 && pass "the pin was high for $h s" || fail "the pin was high for $h s, not 1.5"
grind run 1 --end-at 2 0.99 > /tmp/out.txt && pass "moved in its last 20 ms, it ends done at its own end, not run out" || fail "moved late: $(tail -n 3 /tmp/out.txt)"
grep -q "^end = moved to 2.000 s at 0.9" /tmp/out.txt && pass "the move came in its last 20 ms" || fail "the move: $(grep '^end' /tmp/out.txt)"
h=$(high)
within "$h" 2.43 2.58 && pass "and the pin was high for its 1 s" || fail "the pin was high for $h s in all, not 2.5"
grind run 1 --end-at 0.5 0.2 > /tmp/out.txt && pass "a run moved sooner ends done" || fail "moved sooner: $(tail -n 3 /tmp/out.txt)"
h=$(high)
within "$h" 2.93 3.08 && pass "at its new end" || fail "the pin was high for $h s in all, not 3"
unsim

echo "-- a signal"
board; sim
$build/coffee-grind --root $tree run 5 > /tmp/out.txt & program=$!
sleep 0.5; t=$(now); kill -TERM $program
wait $program && fail "a signal ended the run as done" || true
grep -q "^run = stopped by a signal" /tmp/out.txt && pass "a signal stops the run" || fail "after a signal: $(tail -n 2 /tmp/out.txt)"
d=$(awk "BEGIN{print $(off_at) - $t}")
within "$d" 0 0.08 && pass "the pin went low $d s after the signal" || fail "the pin went low $d s after the signal"
unsim

echo "-- killed"
board; sim
$build/coffee-grind --root $tree run 5 > /tmp/out.txt & program=$!
sleep 0.5; t=$(now); kill -9 $program 2>/dev/null || true; wait $program 2>/dev/null || true
sleep 0.5
d=$(awk "BEGIN{print $(off_at) - $t}")
within "$d" 0 0.3 && pass "killed, the pulse ended by itself $d s later" || fail "killed: the pin went low $d s later ($(cat $tree/motor.log))"
unsim

echo "-- frozen"
board; sim
$build/coffee-grind --root $tree run 5 > /tmp/out.txt & program=$!
sleep 0.5; kill -STOP $program; sleep 0.6; kill -CONT $program
wait $program && fail "a frozen run ended as done" || true
grep -q "ran out" /tmp/out.txt && pass "frozen past its pulse, it says the pulse ran out" || fail "after a freeze: $(tail -n 2 /tmp/out.txt)"
[ "$(ons)" = 1 ] && pass "and it does not start the motor again" || fail "it started again: $(cat $tree/motor.log)"
unsim

echo "-- cases that must fail"
board; sim --clock-off
grind run 1 > /tmp/out.txt && fail "a timer with its clock off went unseen" || { grep -q "TIM2 does not answer" /tmp/out.txt && pass "a timer with its clock off is refused" || fail "clock off: $(cat /tmp/out.txt)"; }
unsim
board; rm $tree/sys/bus/counter/devices/counter0
grind status > /tmp/out.txt && fail "no counter went unseen" || { grep -q "no counter under 40000000.timer" /tmp/out.txt && pass "no counter is refused" || fail "no counter: $(cat /tmp/out.txt)"; }
exit $ok
