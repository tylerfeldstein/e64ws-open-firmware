#!/bin/sh
# The control program's checks, run by ../test.sh inside its container with the build folder as $1: coffee-control
# with --root on one made-up board (../trees.sh) with every part, beside the adjustment's and the grind motor's
# simulators. The scale's converter is a FIFO fed in real time at 20 kHz: empty for 3 s, then 18 g. Asked over its
# socket: the state, a tare, a move of the discs, the stock's grinds by weight and by time, of a recipe, manual and the
# purge, stopped
# and aborted, each counted and a recipe's logged, a recipe's time adjusted to where the discs are, requests it must refuse; a signal ends it with the discs
# back at 0. Its database takes the stock's data at its first start, the stock's newest rows from its -wal included,
# its secrets never given out, and not again at the next. The alerts the stock's log left active are listed at its
# start, acknowledged one by one and all at once, and its raises given as the history (and coffee-alerts-test checks
# the stock's AlertManager on a database of its own first). The radio module, radio-sim.py on a pseudo-terminal: its
# pongs, the nozzle light through a grind, the colour picker and a colour's setting, its silence; the load cell's
# calibration with the made-up scale's 1000 g, stored and logged, with the reminder, a custom weight and a timeout; the
# counters, the discs' usage reset, the statistics and the logs (and coffee-devices-test checks the line, the light and
# the calibration on their own first). The disc calibration, on a board of its own whose
# discs touch 3 µm below the start, to their zero and stored, and the lower limit. Then the cases that must fail: a
# locked store, no watchdog, a scale that stops, a stock database it cannot take whole.
set -eu
build=$1
here=$(cd "$(dirname "$0")" && pwd)
tree=/tmp/control
ok=0
pass() { echo "ok    $1"; }
fail() { echo "FAIL  $1"; ok=1; }
. $here/../trees.sh

board() {
	rm -rf $tree; mkdir -p $tree/run
	adjustment_tree 0; grind_tree; scale_tree; radio_tree; stock_tree "${1:-}"
	: > $tree/dev/watchdog
	mkfifo $tree/dev/iio:device1
}
feed() {
	python3 -I -c '
import os, random, struct, sys, time
fd = os.open(sys.argv[1], os.O_RDWR)   # open for writing without waiting for a reader
random.seed(1)
start = time.monotonic()
sent = 0
put = None
while time.monotonic() - start < 500:
    try:
        with open(sys.argv[2]) as f:   # the weight on the scale, when the check sets it
            put = float(f.read())
    except (OSError, ValueError):
        pass
    due = int((time.monotonic() - start) * 20000)
    out = []
    for i in range(sent, due):
        grams = 0.0 if i < 60000 else 18.0
        if put is not None:
            grams = put
        out.append(int(round(29776.0 - grams / 0.0777967947720554 + random.gauss(0, 25.7))))
    if out:
        os.write(fd, struct.pack("<%dH" % len(out), *out))
    sent = due
    time.sleep(0.01)
' $tree/dev/iio:device1 $tree/grams & feed=$!
}
sims() {
	python3 -I $here/../adjustment/sim.py $tree ${floor:+--floor $floor} & asim=$!
	python3 -I $here/../grind/sim.py $tree & gsim=$!
	python3 -I $here/radio-sim.py $tree & rsim=$!
	for w in $(seq 1 40); do [ -e $tree/dev/ttySTM1 ] && break; sleep 0.05; done
}
unsims() { for p in $feed $asim $gsim $rsim; do kill $p 2>/dev/null || true; done; wait 2>/dev/null || true; }
# Run in the foreground only: in the background, $! would be a subshell's, not the program's.
control() { $build/coffee-control --root $tree --socket /run/control.sock "$@"; }
ask() { $build/coffee-control --root $tree --socket /run/control.sock ask "$1"; }
field() { python3 -I -c 'import json, sys; print(json.loads(sys.stdin.readline()).get(sys.argv[1]))' "$1"; }
within() { awk "BEGIN{exit !($1 >= $2 && $1 <= $3)}"; }
# The grind motor's last run, in seconds, from the simulator's log.
last_run() { awk '$1=="on"{t=$2} $1=="off"{s=$2-t} END{printf "%.3f", s+0}' $tree/motor.log; }
runs() { grep -c '^on' $tree/motor.log 2>/dev/null || echo 0; }
grind_field() { python3 -I -c 'import json, sys; print(json.loads(sys.stdin.readline())[sys.argv[1]].get(sys.argv[2]))' "$1" "$2"; }
wait_idle() { for w in $(seq 1 40); do [ "$(ask '{"get":"state"}' | field grinding)" = False ] && return 0; sleep 0.25; done; return 1; }
signed() { c=$(adjustment_count); [ "$c" -ge 32768 ] && c=$((c - 65536)); echo $c; }

echo "-- the alerts' own checks"
$build/coffee-alerts-test || ok=1

echo "-- the radio's, the light's and the load cell calibration's own checks"
$build/coffee-devices-test || ok=1

echo "-- the network's watch of its gateway"
$build/coffee-network-test || ok=1

echo "-- a run"
# The users of our own programs, as board/users.table makes them on the grinder, in the group coffee [the security
# review's item 5].
groupadd -f coffee
for u in coffee-app coffee-ares coffee-bookoo; do id $u > /dev/null 2>&1 || useradd -r -U -G coffee -M -s /bin/false $u; done
# The scale empty until the check puts 18 g on, after the tare: nothing here waits on the feed's clock.
board; echo 0 > $tree/grams; feed; sims; sleep 0.3
# 32 old grind traces: a new one leaves 30 at most, the oldest gone.
mkdir -p $tree/var/log/coffee/grinds
for n in $(seq 10 41); do echo old > $tree/var/log/coffee/grinds/20260101-0000$n-000.txt; done
$build/coffee-control --root $tree --socket /run/control.sock --seconds 150 > /tmp/control.txt & program=$!
sleep 1
grep -q "^control = listening" /tmp/control.txt && pass "it listens on its socket" || fail "not listening: $(cat /tmp/control.txt)"
s=$(ask '{"get":"state"}' || true)
[ "$(echo "$s" | field counts)" = 0 ] && [ "$(echo "$s" | field stored_um)" = 68.8 ] && pass "the state: counts 0, stored 68.8 µm" || fail "state: $s"
sleep 1.5
ask '{"do":"tare"}' > /dev/null && pass "a tare is taken" || fail "tare refused"
s=$(ask '{"get":"state"}')
w=$(echo "$s" | field weight_g)
within "$w" -0.3 0.3 && [ "$(echo "$s" | field stable)" = True ] && pass "empty after the tare: $w g, stable" || fail "after the tare: $s"
echo 18 > $tree/grams
sleep 2.5
w=$(ask '{"get":"state"}' | field weight_g)
within "$w" 17.7 18.3 && pass "18 g put on reads $w g" || fail "18 g reads $w g"

echo "-- the database"
grep -q "^control = took the stock's data into the database" /tmp/control.txt && pass "at its first start it took the stock's data" || fail "no import: $(cat /tmp/control.txt)"
r=$(ask '{"get":"recipes"}' || true)
echo "$r" | python3 -I -c '
import json, sys
r = json.loads(sys.stdin.readline())["recipes"]
assert [x["recipe_index"] for x in r] == [1, 2, 3], r
assert r[0]["mode"] == "ByWeight" and r[0]["amount"] == 18000 and r[0]["coarseness_um"] == 70 and r[0]["type"] == "DoubleShot", r[0]
assert r[1]["mode"] == "ByTime" and r[1]["amount"] == 6500, r[1]
assert r[2]["mode"] == "Manually" and r[2]["active"] == 0, r[2]
' && pass "the three recipes read back in their order and units, the newest from the stock's -wal" || fail "recipes: $r"
s=$(ask '{"get":"settings"}' || true)
echo "$s" | python3 -I -c '
import json, sys
s = json.loads(sys.stdin.readline())["settings"]
assert s["Role.Owner.LoginData"] == "set" and s["Wifi.StaPassword"] == "set", "a secret given out"
assert "secret" not in json.dumps(s), "a secret given out"
ours = {"Cloud.InternetAlertPopupAccepted": "false", "Gbs.Algo.PreventAgsaBrewtimeRange_ms": "0"}   # defaults of our own table
assert not any(k.startswith(("Cloud.", "Gbs.")) and s[k] != ours.get(k) for k in s) and "Version" not in s, "the cloud or GbS taken"
assert s["Grinding.OvershootWeight"] == "116" and s["Wifi.StaSsid"] == "net" and "Coffee.ImportedFromStock" in s
assert "System.Language" not in s, "the language taken: ours is in English alone"
' && pass "the settings: taken, secrets only as set, nothing of the cloud or the language" || fail "settings: $s"
ask '{"get":"portafilters"}' | grep -q '"weight_mg":610000' && pass "the portafilters are there" || fail "portafilters"
ask '{"get":"counters"}' | grep -q '"motorRunsCount":134' && pass "the counters are there" || fail "counters"

echo "-- each user its own requests"
as() { setpriv --reuid=$1 --regid=$1 --init-groups $build/coffee-control --root $tree --socket /run/control.sock ask "$2"; }
[ "$(stat -c '%U:%G %a' $tree/run/control.sock)" = "root:coffee 660" ] && pass "the socket is root:coffee 0660" || fail "the socket is $(stat -c '%U:%G %a' $tree/run/control.sock)"
as nobody '{"get":"state"}' > /dev/null 2>&1 && fail "a user not in the group asked it" || pass "a user not in the group cannot ask it"
as coffee-app '{"get":"recipes"}' > /dev/null && pass "coffee-app reads the recipes" || fail "coffee-app's reading refused"
as coffee-ares '{"get":"state"}' > /dev/null && pass "coffee-ares reads the state" || fail "coffee-ares's state refused"
as coffee-ares '{"do":"ares","link":"advertising","peer":""}' > /dev/null && pass "coffee-ares says its link" || fail "coffee-ares's link refused"
as coffee-bookoo '{"do":"bookoo","found":[],"searching":false}' > /dev/null && pass "coffee-bookoo says the scales found" || fail "coffee-bookoo's scales refused"
as coffee-app '{"do":"ares","forget":true}' > /dev/null && pass "coffee-app forgets the Data S, as the panel does" || fail "coffee-app's forget refused"
for refused in 'coffee-app {"do":"grind","seconds":1}' 'coffee-app {"do":"purge"}' 'coffee-app {"do":"bookoo","shot":{"brew_ms":1000,"weight_mg":1000}}' \
	'coffee-app {"do":"ares","link":"linked","peer":"x"}' 'coffee-app {"do":"ares","pair":false}' 'coffee-app {"do":"ares","pair":true,"forget":true}' 'coffee-ares {"do":"grind","seconds":1}' 'coffee-ares {"do":"ares","answer":3,"apply":true}' \
	'coffee-ares {"get":"recipes"}' 'coffee-bookoo {"do":"tare"}' 'coffee-bookoo {"do":"bookoo","pair":"D1:05:1A:A1:15:2D"}' \
	'coffee-bookoo {"do":"bookoo","link":"connected","grind":true}' 'coffee-bookoo {"get":"info"}'; do
	user=${refused%% *}; request=${refused#* }
	as $user "$request" > /tmp/answer.txt && fail "$user was answered: $request" ||
		{ [ "$(field error < /tmp/answer.txt)" = "not yours to ask" ] && pass "$user refused: $request" || fail "$user: $(cat /tmp/answer.txt)"; }
done
[ "$(ask '{"get":"state"}' | field grinding)" = False ] && pass "  and no grind started" || fail "a refused grind ran"

echo "-- no password and no sign-in [my decision, 2026-12-03]"
ask '{"do":"sign_in","role":"Owner","password":"x"}' > /tmp/answer.txt && fail "a sign-in answered" || pass "there is no sign-in to ask"
ask '{"get":"info"}' | grep -q '"grinder_type":' && pass "the grinder's type is given" || fail "no grinder_type in info"

ask '{"do":"move","counts":100}' > /dev/null && pass "a move to 100 counts starts" || fail "a move to 100 refused"
ask '{"do":"move","counts":50}' > /tmp/answer.txt && fail "a second move while moving went" || pass "a second move while the first runs is refused: $(field error < /tmp/answer.txt)"
# By way of the stock's swing position, 30 µm above: up and back down, some seconds.
for n in $(seq 1 40); do [ "$(ask '{"get":"state"}' | field moving)" = False ] && break; sleep 0.5; done
s=$(ask '{"get":"state"}'); c=$(echo "$s" | field counts)
[ "$(echo "$s" | field move)" = there ] && within "$c" 97 103 && pass "the discs went to $c" || fail "the move: $s"
ask '{"do":"move","counts":20000}' > /tmp/answer.txt && fail "a move past the stock's 391 µm went" || pass "a move past the stock's 391 µm is refused: $(field error < /tmp/answer.txt)"

echo "-- grinding"
ask '{"do":"grind","seconds":1}' > /dev/null && pass "a grind by time of 1 s starts" || fail "a grind refused"
ask '{"do":"grind","seconds":1}' > /dev/null && fail "a second grind while grinding went" || pass "a second grind while grinding is refused"
ask '{"do":"move","counts":10}' > /dev/null && fail "a move while grinding went" || pass "a move while grinding is refused"
sleep 0.5
[ "$(ask '{"get":"state"}' | grind_field grind state)" = GbtGrind ] && pass "it is in the stock's state 16, GbtGrind" || fail "not in GbtGrind"
wait_idle
s=$(ask '{"get":"state"}'); h=$(last_run)
[ "$(echo "$s" | grind_field last_grind ok)" = True ] && [ "$(echo "$s" | grind_field last_grind what)" = GbT ] && within "$h" 0.95 1.08 && pass "it ran $h s, then waited out its post-grind phase" || fail "the grind: $h s, $s"
n=$(runs)
ask '{"do":"grind","seconds":61}' > /dev/null && pass "a grind of 61 s starts, as the stock's does" || fail "a grind of 61 s refused"
wait_idle; s=$(ask '{"get":"state"}')
[ "$(echo "$s" | grind_field last_grind failed)" = IllegalMaxGbtTime ] && [ "$(runs)" = "$n" ] && pass "and fails at once, IllegalMaxGbtTime, the motor never on" || fail "61 s: runs $(runs), were $n: $(cat $tree/motor.log | tr "\n" " ")"
ask '{"do":"grind","seconds":0.1}' > /dev/null; wait_idle
[ "$(ask '{"get":"state"}' | grind_field last_grind failed)" = IllegalMinGbtTime ] && [ "$(runs)" = "$n" ] && pass "a grind of 0.1 s fails, IllegalMinGbtTime" || fail "0.1 s"

ask '{"do":"grind","recipe":2}' > /dev/null && pass "recipe 2, 6.5 s by time at 65 µm, starts" || fail "recipe 2 refused"
[ "$(ask '{"get":"state"}' | grind_field grind state)" = WaitForDiscs ] && pass "it waits for the discs first, as the stock's ensureAgsaCompleted" || fail "no wait for the discs"
for w in $(seq 1 40); do [ "$(ask '{"get":"state"}' | grind_field grind state)" = GbtGrind ] && break; sleep 0.25; done
c=$(ask '{"get":"state"}' | field counts)
within "$c" -189 -153 && pass "the discs went to 65 µm, $c counts, within the stock's 0.4 µm, then it grinds" || fail "the discs at $c for 65 µm"
sleep 1
ask '{"do":"stop"}' > /dev/null; wait_idle
s=$(ask '{"get":"state"}'); h=$(last_run)
[ "$(echo "$s" | grind_field last_grind ok)" = True ] && within "$h" 0.8 1.4 && pass "a stop ends it early, after $h s" || fail "recipe 2 stopped: $h s, $s"
ask '{"do":"grind","recipe":1}' > /dev/null && pass "recipe 1, 18 g by weight at 70 µm, starts" || fail "recipe 1 refused"
for w in $(seq 1 40); do [ "$(ask '{"get":"state"}' | grind_field grind state)" = GbwGrind ] && break; sleep 0.25; done
[ "$(ask '{"get":"state"}' | grind_field grind state)" = GbwGrind ] && pass "it is in the stock's state 21, GbwGrind" || fail "not in GbwGrind"
wait_idle; s=$(ask '{"get":"state"}'); h=$(last_run)
[ "$(echo "$s" | grind_field last_grind failed)" = NoWeightIncrease ] && within "$h" 1.9 2.4 && pass "nothing lands on the scale: NoWeightIncrease after $h s, as the stock's" || fail "by weight: $h s, $s"
[ "$(echo "$s" | field overshoot_ug)" = 116 ] && pass "nothing learnt from a failed grind: the overshoot is the stock's default, none being set" || fail "overshoot: $s"
echo "-- the grind's trace"
sleep 3.5
traces=$tree/var/log/coffee/grinds
last=$(ls $traces | sort | tail -n 1)
[ "$(ls $traces | wc -l)" -le 30 ] && [ ! -e $traces/20260101-000010-000.txt ] && pass "at most 30 traces are kept, the oldest removed" || fail "traces: $(ls $traces | wc -l): $(ls $traces | head -3)"
head -n 1 $traces/$last | grep -q '"distance_um":' && grep -q '^[0-9]* # recipe 1$' $traces/$last && pass "the trace names the distance and recipe 1" || fail "header: $(head -n 3 $traces/$last)"
grep -q '^[0-9]* GbwGrind ' $traces/$last && pass "a line every tick, in GbwGrind" || fail "no GbwGrind line: $(head -n 5 $traces/$last)"
grep -q '# motor run' $traces/$last && grep -q '# motor stop' $traces/$last && pass "the motor's run and stop are in it" || fail "no motor events: $(grep '#' $traces/$last | head)"
grep -q '# grind {.*NoWeightIncrease' $traces/$last && pass "and the grind's result" || fail "no result: $(grep '# grind' $traces/$last)"
tail -n 1 $traces/$last | grep -q '# end: all idle 3 s' && pass "it ends 3 s after the grind" || fail "its end: $(tail -n 2 $traces/$last)"
[ "$(wc -c < $traces/$last)" -lt 1048576 ] && pass "under its 1 MB" || fail "too big: $(wc -c < $traces/$last)"
ask '{"do":"grind","recipe":3}' > /dev/null && fail "an inactive recipe went" || pass "recipe 3, not active, is refused"
python3 -I -c '
import sqlite3, sys
db = sqlite3.connect(sys.argv[1])
db.execute("INSERT INTO recipe_data (recipe_data_id, recipe_uuid, recipe_mode_id, recipe_amount, recipe_type_id, recipe_icon_id, recipe_coarseness) VALUES (9, \"uuid-9\", 3, 5000, 2, 4, 85)")
db.execute("INSERT INTO recipe_entries VALUES (4, 9, 1, 0, NULL)")
db.commit()
' $tree/var/lib/coffee/coffee.db
ask '{"do":"grind","recipe":4}' > /tmp/answer.txt && pass "a recipe at 85 µm, 16.2 µm past the stored 68.8, grinds" || fail "a recipe at 85 µm refused: $(field error < /tmp/answer.txt)"
ask '{"do":"stop"}' > /dev/null; wait_idle
for n in $(seq 1 40); do [ "$(ask '{"get":"state"}' | field moving)" = False ] && break; sleep 0.25; done
ask '{"do":"grind","recipe":9}' > /dev/null && fail "a recipe that is not there went" || pass "a recipe that is not there is refused"

ask '{"do":"manual"}' > /dev/null && pass "a manual grind starts" || fail "manual refused"
sleep 1.2
[ "$(ask '{"get":"state"}' | grind_field grind state)" = ManualGrind ] && pass "it runs until stopped, the stock's state 11" || fail "not in ManualGrind"
ask '{"do":"stop"}' > /dev/null; wait_idle
s=$(ask '{"get":"state"}'); h=$(last_run)
[ "$(echo "$s" | grind_field last_grind what)" = Manual ] && [ "$(echo "$s" | grind_field last_grind ok)" = True ] && within "$h" 1.0 1.6 && pass "a stop ends it after $h s" || fail "manual: $h s, $s"

ask '{"do":"purge"}' > /dev/null && pass "a purge starts" || fail "purge refused"
wait_idle; s=$(ask '{"get":"state"}'); h=$(last_run)
[ "$(echo "$s" | grind_field last_grind what)" = Purge ] && within "$h" 0.15 0.28 && pass "the purge ran $h s, the stock's 200 ms with no setting (on the bench the values come in bursts, and the simulator looks at the pin now and then)" || fail "purge: $h s, $s"

ask '{"do":"grind","seconds":5}' > /dev/null; sleep 0.6
ask '{"do":"abort"}' > /dev/null; wait_idle
s=$(ask '{"get":"state"}'); h=$(last_run)
[ "$(echo "$s" | grind_field last_grind failed)" = UserAbort ] && within "$h" 0.4 1.0 && tail -n 1 $tree/motor.log | grep -q '^off' && pass "an abort fails it, UserAbort, the motor off after $h s" || fail "abort: $h s, $s"

g=$(ask '{"get":"grinds","n":5}')
echo "$g" | python3 -I -c '
import json, sys
g = json.loads(sys.stdin.readline())["grinds"]
assert len(g) == 3, g
weight, new, old = g
assert weight["recipe_index"] == 1 and weight["successful"] == 0 and weight["weight_mg"] < 1000 and 696 <= weight["ddd"] <= 704, weight
assert new["recipe_index"] == 2 and new["successful"] == 1 and new["trigger"] == 1 and 646 <= new["ddd"] <= 654, new   # 65 µm, within 0.4
assert 800 <= new["duration_ms"] <= 1400 and len(new["uuid"]) == 36 and new["time"].endswith("Z"), new
assert old["uuid"] == "g-1", old
' && pass "the recipe grinds are logged in the stock's units, the failed one unsuccessful; the others are not" || fail "grinds: $g"
c=$(ask '{"get":"counters"}')
echo "$c" | python3 -I -c '
import json, sys
c = json.loads(sys.stdin.readline())["counters"]
assert c["motorRunsCount"] == 134 + 6, c
assert 9000 + 50 <= c["motorTime100ms"] <= 9000 + 85 and c["discUsageTime100ms"] == 84777 + c["motorTime100ms"] - 9000, c
' && pass "six runs of the motor counted, and their time" || fail "counters: $c"
ask 'not json' > /dev/null && fail "not JSON went" || pass "a request that is not JSON is refused"
ask '{"do":"dance"}' > /dev/null && fail "an unknown request went" || pass "an unknown request is refused"

fed=$(wc -c < $tree/dev/watchdog)
[ "$fed" -ge 6 ] && pass "the watchdog was fed $fed times" || fail "the watchdog was fed $fed times"
kill -TERM $program; wait $program && pass "a signal ends it cleanly" || fail "after a signal: $(tail -n 3 /tmp/control.txt)"
c=$(signed)
within "$c" -3 3 && pass "the discs back at 0 at its end: $c" || fail "at its end the discs are at $c"
[ ! -e $tree/run/control.sock ] && pass "the socket is gone" || fail "the socket is left"
python3 -I -c '
import sqlite3, sys
db = sqlite3.connect(sys.argv[1])
keys = [k for (k,) in db.execute("SELECT key FROM machine_config")]
assert "gbwAdcToWeightC1" in keys and "productionWifiPassword" not in keys and "cloudBaseUrl" not in keys, keys
assert db.execute("SELECT count(*) FROM grind_log").fetchone()[0] == 3
' $tree/var/lib/coffee/coffee.db && pass "the machine configuration without the factory's or the cloud's keys, and the grind log" || fail "machine_config or grind_log"
python3 -I -c '
import sqlite3, sys
db = sqlite3.connect(sys.argv[1]); db.execute("INSERT INTO settings VALUES (\"Grinding.PurgeValueMs\", \"999\")"); db.commit()
' $tree/run/stock-db/HsgSqlite.db
sum_before=$(cat $tree/run/stock-db/* | md5sum)
control --seconds 2 > /tmp/control.txt || true
grep -q "took the stock's data" /tmp/control.txt && fail "the stock's data was taken a second time" || pass "at its next start it takes nothing again"
ask_db() { python3 -I -c 'import sqlite3, sys; print(sqlite3.connect(sys.argv[1]).execute(sys.argv[2]).fetchone())' $tree/var/lib/coffee/coffee.db "$1"; }
[ "$(ask_db "SELECT value FROM settings WHERE key = 'Grinding.PurgeValueMs'")" = None ] && pass "so a later change of the stock's is not in ours" || fail "a later change was taken"
[ "$(cat $tree/run/stock-db/* | md5sum)" = "$sum_before" ] && pass "the stock's files are as they were" || fail "the stock's files changed"
unsims

echo "-- the buttons and the portafilter"
board; echo 0 > $tree/grams; feed; sims; sleep 0.3
python3 -I -c '
import sqlite3, sys
db = sqlite3.connect(sys.argv[1]); db.execute("INSERT INTO settings VALUES (\"Grinding.Portafilter.DetectionEnabled\", \"true\")")
# Two alerts active in the stock'"'"'s log, NTC1 failed (11) and Unreliable GbW operation (32), and one revoked (12).
db.executemany("INSERT INTO alert_log VALUES (?,?,?,?,?,?,?)", [(2,11,"{ntc1}","2026-11-02T08:01:00Z","",1,None),
    (3,32,"{gbw}","","",1,None), (4,12,"{ntc2}","","",1,None), (5,12,"{ntc2-off}","","",0,4)])
db.commit()
' $tree/run/stock-db/HsgSqlite.db
# A routine that failed with nothing in the cup, last in the stock's grind log, which the start imports: no dose
# (2026-12-05, a 0 g Failure between two good doses on the grinder).
set -- $(python3 -I -c '
import sqlite3, sys
db = sqlite3.connect(sys.argv[1]); c = db.execute("SELECT * FROM grind_log ORDER BY grind_id DESC LIMIT 1")
names = [d[0] for d in c.description]; row = dict(zip(names, c.fetchone()))
dose = db.execute("SELECT grind_id, recipe_index FROM grind_log WHERE grind_successfull != 0 OR grind_weight >= 1000 ORDER BY grind_id DESC LIMIT 1").fetchone()
row.update(grind_id=row["grind_id"] + 1, grind_uuid="failed-0g", grind_weight=0, grind_successfull=0, recipe_index=dose[1] % 2 + 1)
db.execute("INSERT INTO grind_log (%s) VALUES (%s)" % (",".join(row), ",".join("?" * len(row))), list(row.values())); db.commit()
print(dose[0], dose[1], row["grind_id"])' $tree/run/stock-db/HsgSqlite.db)
dose=$1 dose_recipe=$2 failed=$3
$build/coffee-control --root $tree --socket /run/control.sock --seconds 480 > /tmp/control.txt & program=$!
sleep 2.5
# The doses, R451 to the Wendougee machine, go on from the grind log's last dose after a restart, never from 0 again,
# and with its recipe: a failed routine of 0 g after it is passed over.
set -- $(ask '{"get":"state"}' | python3 -I -c 'import json, sys; a = json.load(sys.stdin)["ares"]; print(a["doses"], a["dose_recipe"])')
[ "$dose" -gt 0 ] && [ "$failed" -gt "$dose" ] && [ "$1" = "$dose" ] && [ "$2" = "$dose_recipe" ] \
	&& pass "after a restart the doses go on from the last dose, $1 of recipe $2, past a failed one of 0 g, $failed" \
	|| fail "the doses after a restart: $1 of recipe $2; the last dose $dose of recipe $dose_recipe, the failed $failed"
routine() { python3 -I -c 'import json, sys; s = json.loads(sys.stdin.readline()); print(s[sys.argv[1]] and s[sys.argv[1]].get(sys.argv[2]))' "$1" "$2"; }
until_routine() { for w in $(seq 1 60); do [ "$(ask '{"get":"state"}' | routine routine running)" = "$1" ] && return 0; sleep 0.25; done; return 1; }
ask '{"do":"button","name":"top","event":"click"}' > /tmp/answer.txt && fail "a click went with the screen not allowing it" || pass "a click while the screen does not allow a grind is refused: $(field error < /tmp/answer.txt)"
ask '{"do":"screen","grind_start":true}' > /dev/null
ask '{"do":"button","name":"top","event":"click"}' > /tmp/answer.txt && fail "a click went with no recipe selected" || pass "and with no recipe selected: $(field error < /tmp/answer.txt)"
n=$(runs)
echo 521 > $tree/grams
for w in $(seq 1 20); do [ "$(ask '{"get":"state"}' | routine portafilter state)" = Recipe ] && break; sleep 0.25; done
s=$(ask '{"get":"state"}')
[ "$(echo "$s" | routine portafilter recipe)" = 1 ] && [ "$(echo "$s" | routine routine trigger)" = PortafilterDetection ] && pass "521 g put on is portafilter 1, 520 g ± 3: its recipe 1 starts by itself" || fail "the portafilter: $s"
[ "$(runs)" = "$n" ] && pass "nothing grinds in the first second (a detected recipe waits it out)" || fail "it ground at once"
for w in $(seq 1 40); do [ "$(ask '{"get":"state"}' | grind_field grind state)" = GbwGrind ] && break; sleep 0.25; done
[ "$(ask '{"get":"state"}' | grind_field grind state)" = GbwGrind ] && pass "then it grinds by weight, the stock's state 21" || fail "no grind by weight: $(ask '{"get":"state"}')"
for w in $(seq 1 30); do [ "$(ask '{"get":"state"}' | grind_field last_grind failed 2>/dev/null)" = NoWeightIncrease ] && break; sleep 0.25; done
sleep 1.5
s=$(ask '{"get":"state"}')
[ "$(echo "$s" | grind_field last_grind failed)" = NoWeightIncrease ] && [ "$(echo "$s" | routine routine running)" = True ] && pass "nothing lands: NoWeightIncrease, and the routine waits for the portafilter to come off" || fail "after the grind: $s"
echo 0 > $tree/grams
until_routine False
s=$(ask '{"get":"state"}')
[ "$(echo "$s" | routine last_routine outcome)" = Failure ] && [ "$(echo "$s" | routine last_routine recipe)" = 1 ] && [ "$(echo "$s" | routine portafilter state)" = None ] && pass "taken off, the routine ends after the dose timeout: a Failure of recipe 1" || fail "after the removal: $s"
ask '{"get":"grinds","n":1}' | grep -q '"recipe_index":1,"successful":0,"time"' && pass "logged once, unsuccessful" || fail "the log: $(ask '{"get":"grinds","n":1}')"

ask '{"do":"select","recipe":3}' > /dev/null && fail "an inactive recipe was selected" || pass "an inactive recipe is not selected"
ask '{"do":"select","recipe":1}' > /dev/null && pass "recipe 1 selected" || fail "select refused"
n=$(runs)
ask '{"do":"button","name":"top","event":"click"}' > /dev/null && pass "a click starts" || fail "a click refused"
until_routine False
s=$(ask '{"get":"state"}'); h=$(last_run)
[ "$(echo "$s" | routine last_routine trigger)" = MainScreenTopButtonSingleClick ] && [ "$(echo "$s" | routine last_grind what)" = Purge ] && within "$h" 0.15 0.28 && [ "$(echo "$s" | routine last_routine recipe)" = 0 ] && pass "a single click is the purge, $h s, with no recipe" || fail "the click: $h s, $s"
ask '{"do":"button","name":"top","event":"long"}' > /dev/null
sleep 1.2
[ "$(ask '{"get":"state"}' | grind_field grind state)" = ManualGrind ] && pass "a long press grinds by hand while held" || fail "the long press: $(ask '{"get":"state"}')"
ask '{"do":"button","name":"top","event":"released"}' > /dev/null
until_routine False
s=$(ask '{"get":"state"}'); h=$(last_run)
[ "$(echo "$s" | routine last_routine outcome)" = Completed ] && within "$h" 0.9 1.7 && pass "let go, it stops after $h s, Completed" || fail "the release: $h s, $s"
ask '{"do":"grind","seconds":2}' > /dev/null
sleep 0.8
ask '{"do":"button","name":"jog","event":"click"}' > /dev/null
sleep 0.3
s=$(ask '{"get":"state"}')
[ "$(echo "$s" | routine routine pause)" = Paused ] && tail -n 1 $tree/motor.log | grep -q '^off' && pass "the jog dial's click pauses a grind by time, the motor off" || fail "the pause: $s"
sleep 1
ask '{"do":"button","name":"jog","event":"click"}' > /dev/null
until_routine False
s=$(ask '{"get":"state"}')
t=$(echo "$s" | routine last_routine time_s)
[ "$(echo "$s" | routine last_routine outcome)" = Completed ] && within "$t" 1.85 2.2 && pass "a second click continues it to its 2 s: $t s" || fail "the continue: $s"
ask '{"do":"grind","seconds":0.5}' > /dev/null
for w in $(seq 1 20); do [ "$(ask '{"get":"state"}' | routine routine uses_top_button)" = True ] && break; sleep 0.25; done
ask '{"do":"button","name":"home","event":"click"}' > /dev/null
sleep 0.3
[ "$(ask '{"get":"state"}' | routine routine running)" = False ] && pass "Home ends the purge's window at once" || fail "home: $(ask '{"get":"state"}')"
ask '{"do":"button","name":"top","event":"wave"}' > /dev/null && fail "an unknown button event went" || pass "an unknown button event is refused"

echo "-- the screen's changes"
recipe_of() { ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; r = [r for r in json.load(sys.stdin)["recipes"] if r["recipe_index"] == int(sys.argv[1])][0]; print(r[sys.argv[2]])' "$1" "$2"; }
[ "$(ask '{"do":"setting","key":"Grinding.DoseTimeout1ms","value":4000}' | field ok)" = True ] && [ "$(ask '{"get":"settings"}' | grind_field settings Grinding.DoseTimeout1ms)" = 4000 ] \
	&& pass "a setting in the stock's range is written" || fail "the dose timeout: $(ask '{"get":"settings"}')"
[ "$(ask '{"do":"setting","key":"Grinding.DoseTimeout1ms","value":60000}' | field ok)" = False ] && pass "out of the stock's range it is refused" || fail "a dose timeout of 60 s went"
[ "$(ask '{"do":"setting","key":"Grinding.PurgeValueMs","value":199}' | field ok)" = False ] && pass "and a purge under 200 ms" || fail "a purge of 199 ms went"
[ "$(ask '{"do":"setting","key":"Wifi.StaPassword","value":"x"}' | field ok)" = False ] && pass "a setting the screen does not change is refused" || fail "the Wi-Fi password was set"
[ "$(ask '{"do":"recipe","recipe":1,"field":"amount","value":15000}' | field ok)" = True ] && [ "$(recipe_of 1 amount)" = 15000 ] \
	&& pass "a recipe's amount is written" || fail "the amount: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":1,"field":"amount","value":30100}' | field ok)" = False ] && pass "a weight over the stock's 30.0 g is refused" || fail "a weight of 30.1 g went"
[ "$(ask '{"do":"recipe","recipe":1,"field":"mode","value":"ByTime"}' | field ok)" = True ] && [ "$(recipe_of 1 mode)" = ByTime ] && [ "$(recipe_of 1 amount)" = 5452 ] \
	&& pass "and its mode, 15.0 g carried over as convertWeightToTime's 5452 ms" || fail "the mode: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":1,"field":"amount","value":61000}' | field ok)" = False ] && pass "a time over 60 s is refused" || fail "a time of 61 s went"
[ "$(ask '{"do":"recipe","recipe":1,"field":"mode","value":"BySync"}' | field ok)" = False ] && pass "an unknown mode is refused" || fail "the mode BySync went"
[ "$(ask '{"do":"recipe","recipe":1,"field":"mode","value":"ByWeight"}' | field ok)" = True ] && [ "$(recipe_of 1 amount)" = 14989 ] \
	&& pass "back by weight, 5452 ms is convertTimeToWeight's 14989 mg" || fail "back by weight: $(recipe_of 1 amount)"
[ "$(ask '{"do":"recipe","recipe":1,"field":"mode","value":"Manually"}' | field ok)" = False ] && [ "$(recipe_of 1 mode)" = ByWeight ] \
	&& pass "by hand is refused: the HSG board's modeManualAllowed is false" || fail "the mode Manually went"
[ "$(ask '{"do":"recipe","recipe":1,"field":"mode","value":"ByWeight"}' | field ok)" = True ] && [ "$(recipe_of 1 amount)" = 14989 ] \
	&& pass "the same mode again changes nothing" || fail "the same mode: $(recipe_of 1 amount)"
[ "$(recipe_of 2 amount)" = 6500 ] && [ "$(recipe_of 2 coarseness_um)" = 65 ] \
	&& [ "$(ask '{"do":"recipe","recipe":2,"field":"coarseness","value":70,"adjust_time":true}' | field ok)" = True ] \
	&& [ "$(recipe_of 2 amount)" = 6438 ] && [ "$(recipe_of 2 coarseness_um)" = 70 ] \
	&& pass "by time, 6.5 s at 65 µm taken to 70 µm with the time adjusted is 6438 ms" || fail "the time adjusted: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":1,"field":"coarseness","value":72,"adjust_time":true}' | field ok)" = True ] \
	&& [ "$(recipe_of 1 amount)" = 14989 ] && [ "$(recipe_of 1 coarseness_um)" = 72 ] \
	&& pass "by weight, the distance is set and the amount left alone" || fail "by weight adjusted: $(ask '{"get":"recipes"}')"
[ "$(recipe_of 2 name)" = "" ] && [ "$(ask '{"do":"recipe","recipe":2,"field":"name","value":"  Morning Shot  "}' | field ok)" = True ] \
	&& [ "$(recipe_of 2 name)" = "Morning Shot" ] && [ "$(recipe_of 1 name)" = "" ] \
	&& pass "a recipe named, its spaces at either end taken off, the others still with none" || fail "the name: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":2,"field":"name","value":"Äpfel Décaf Brü"}' | field ok)" = True ] && [ "$(recipe_of 2 name)" = "Äpfel Décaf Brü" ] \
	&& [ "$(ask '{"do":"recipe","recipe":2,"field":"name","value":"Sixteen chars ok"}' | field ok)" = True ] \
	&& pass "accents count as one character each, and 16 is allowed" || fail "accents or 16: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":2,"field":"name","value":"Seventeen chars x"}' | field ok)" = False ] \
	&& [ "$(ask '{"do":"recipe","recipe":2,"field":"name","value":"Tab\there"}' | field ok)" = False ] \
	&& [ "$(ask '{"do":"recipe","recipe":2,"field":"name","value":7}' | field ok)" = False ] \
	&& [ "$(ask '{"do":"recipe","recipe":99,"field":"name","value":"Nowhere"}' | field ok)" = False ] && [ "$(recipe_of 2 name)" = "Sixteen chars ok" ] \
	&& pass "17 characters, a control character, a number and a recipe not there are refused, the name kept" || fail "a bad name went: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":2,"field":"name","value":"   "}' | field ok)" = True ] && [ "$(recipe_of 2 name)" = "" ] \
	&& pass "only spaces clears it: Recipe 2 again" || fail "the name not cleared: $(ask '{"get":"recipes"}')"
# Up to 20 s: a drive by way of the stock's 30 µm swing position takes some seconds.
until_still() { for w in $(seq 1 80); do [ "$(ask '{"get":"state"}' | field moving)" = False ] && return 0; sleep 0.25; done; return 1; }
c0=$(ask '{"get":"state"}' | field counts)
ask '{"do":"recipe_dd_changed","recipe":1}' > /dev/null; sleep 1.5
c=$(ask '{"get":"state"}' | field counts)
within "$c" $((c0 - 5)) $((c0 + 5)) && pass "a recipe's new distance moves nothing with Agsa.AgsaUponRecipeChange unset, as on the grinder: $c" || fail "it moved, $c0 to $c"
python3 -I -c '
import sqlite3, sys
db = sqlite3.connect(sys.argv[1]); db.execute("INSERT OR REPLACE INTO settings VALUES (\"Agsa.AgsaUponRecipeChange\", \"true\")"); db.commit()
' $tree/var/lib/coffee/coffee.db
ask '{"do":"screen","grind_start":false}' > /dev/null
ask '{"do":"recipe_dd_changed","recipe":2}' > /dev/null
ask '{"do":"recipe_dd_changed","recipe":1}' > /dev/null; sleep 1.5
c=$(ask '{"get":"state"}' | field counts)
within "$c" $((c0 - 5)) $((c0 + 5)) && pass "with it on, the move waits while a menu is open, and recipe 2, not the last driven, moves nothing" || fail "it moved in a menu, $c0 to $c"
ask '{"do":"screen","grind_start":true}' > /dev/null; sleep 0.3; until_still
s=$(ask '{"get":"state"}'); c=$(echo "$s" | field counts)
within "$c" 138 150 && [ "$(echo "$s" | field target_um)" = 72.0 ] && pass "the menu left, the discs go to recipe 1's 72 µm: $c counts" || fail "no move at the menu's end: $s"
ask '{"do":"recipe","recipe":1,"field":"coarseness","value":80}' > /dev/null
ask '{"do":"recipe_dd_changed","recipe":1}' > /dev/null; sleep 0.3; until_still
s=$(ask '{"get":"state"}'); c=$(echo "$s" | field counts)
within "$c" 498 510 && [ "$(echo "$s" | field target_um)" = 80.0 ] \
	&& pass "80 µm, 11.2 µm past the stored 68.8, is driven: $c counts" || fail "80 µm: $s"
ask '{"do":"recipe","recipe":1,"field":"coarseness","value":70}' > /dev/null
[ "$(ask '{"do":"recipe","recipe":99,"field":"active","value":true}' | field ok)" = False ] && pass "a recipe that is not there is refused" || fail "recipe 99 went"
[ "$(ask '{"do":"recipe","recipe":1,"field":"type","value":"Custom"}' | field ok)" = True ] && [ "$(recipe_of 1 type)" = Custom ] \
	&& pass "its type" || fail "the type: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":1,"field":"type","value":"Ristretto"}' | field ok)" = False ] && pass "an unknown type is refused" || fail "the type Ristretto went"
[ "$(ask '{"do":"recipe","recipe":1,"field":"icon","value":"SingleCup"}' | field ok)" = True ] && [ "$(recipe_of 1 icon)" = SingleCup ] \
	&& pass "its icon" || fail "the icon: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":1,"field":"icon","value":"Mug"}' | field ok)" = False ] && pass "an unknown icon is refused" || fail "the icon Mug went"
[ "$(ask '{"do":"recipe","recipe":1,"field":"brew_weight","value":36000}' | field ok)" = True ] && [ "$(recipe_of 1 brew_weight_mg)" = 36000 ] \
	&& pass "its brew weight" || fail "the brew weight: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":1,"field":"brew_weight","value":9000}' | field ok)" = False ] && pass "a brew weight under the stock's 10 g is refused" || fail "a brew weight of 9 g went"
[ "$(ask '{"do":"recipe","recipe":1,"field":"brew_time","value":30000}' | field ok)" = True ] && [ "$(recipe_of 1 brew_time_ms)" = 30000 ] \
	&& pass "its brew time" || fail "the brew time: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":1,"field":"brew_time","value":14000}' | field ok)" = False ] && pass "a brew time under the stock's 15 s is refused" || fail "a brew time of 14 s went"

echo "-- the Wendougee link, as coffee-ares says it"
ares_field() { python3 -I -c 'import json, sys; a = json.loads(sys.stdin.readline())["ares"]; print(a[sys.argv[1]] if sys.argv[1] != "adjustment" or a["adjustment"] is None else "%(direction)s %(size)s %(counter)s" % a["adjustment"])' "$1"; }
[ "$(ask '{"get":"state"}' | ares_field link)" = off ] && pass "nothing said yet: off" || fail "the link before a word: $(ask '{"get":"state"}' | ares_field link)"
[ "$(ask '{"do":"ares","link":"linked","peer":"34:CD:B0:E3:7C:F2"}' | field ok)" = True ] && [ "$(ask '{"get":"state"}' | ares_field link)" = linked ] \
	&& [ "$(ask '{"get":"state"}' | ares_field peer)" = 34:CD:B0:E3:7C:F2 ] && pass "linked, and its peer" || fail "linked: $(ask '{"get":"state"}')"
[ "$(ask '{"do":"ares","link":"paired"}' | field ok)" = False ] && pass "a link it does not know is refused" || fail "the link paired went"
# Only the paired Data S's adjustments, one a dose ground (../../research/wendougee-link.md, "On the grinder's side").
[ "$(ask '{"do":"ares","adjustment":{"direction":0,"size":5,"counter":2}}' | field error)" = "no Data S is paired" ] \
	&& pass "with no Data S paired, an adjustment is refused" || fail "unpaired, an adjustment went"
[ "$(ask '{"do":"setting","key":"Wendougee.Peer","value":"AA:BB:CC:DD:EE:FF"}' | field ok)" = False ] && [ "$(ask '{"get":"state"}' | ares_field paired)" = "" ] \
	&& pass "an address set as a setting is refused: it is paired with it connected" || fail "Wendougee.Peer set as a setting"
[ "$(ask '{"do":"ares","pair":true}' | field ok)" = True ] && [ "$(ask '{"get":"state"}' | ares_field paired)" = 34:CD:B0:E3:7C:F2 ] \
	&& pass "the machine connected paired: 34:CD:B0:E3:7C:F2" || fail "pair: $(ask '{"get":"state"}' | ares_field paired)"
[ "$(ask '{"do":"ares","adjustment":{"direction":3,"size":5,"counter":3}}' | field ok)" = False ] && pass "a direction past 2 is refused" || fail "direction 3 went"
[ "$(ask '{"do":"ares","adjustment":{"direction":0,"size":5}}' | field ok)" = False ] && pass "an adjustment without its counter is refused" || fail "no counter went"
[ "$(ask '{"do":"ares","adjustment":{"direction":0,"size":5,"counter":3}}' | field ok)" = True ] && [ "$(ask '{"get":"state"}' | ares_field adjustment)" = "0 5 3" ] \
	&& pass "the machine's adjustment kept: finer by 5" || fail "the adjustment: $(ask '{"get":"state"}')"
[ "$(ask '{"do":"ares","adjustment":{"direction":0,"size":5,"counter":4}}' | field error)" = "no dose ground since the last adjustment" ] \
	&& [ "$(ask '{"get":"state"}' | ares_field adjustment)" = "0 5 3" ] && pass "a second adjustment on the same dose is refused" || fail "a second on one dose went"
ask '{"do":"ares","link":"linked","peer":"AA:BB:CC:DD:EE:FF"}' > /dev/null
[ "$(ask '{"do":"ares","adjustment":{"direction":0,"size":5,"counter":5}}' | field error)" = "not from the paired Data S, 34:CD:B0:E3:7C:F2" ] \
	&& pass "an adjustment from another address is refused" || fail "a foreign address's adjustment went"
ask '{"do":"ares","link":"linked","peer":"34:CD:B0:E3:7C:F2"}' > /dev/null
ask '{"do":"tare"}' > /dev/null
[ "$(ask '{"get":"state"}' | ares_field adjustment)" = "0 5 3" ] && pass "another request leaves it" || fail "a tare took the adjustment"
[ "$(ask '{"do":"distance","um":500}' | field ok)" = False ] && [ "$(ask '{"get":"state"}' | ares_field adjustment)" = "0 5 3" ] \
	&& pass "a distance refused leaves it" || fail "a refused distance: $(ask '{"get":"state"}' | ares_field adjustment)"
ask '{"do":"distance","um":69.4}' > /dev/null; sleep 0.3; until_still
[ "$(ask '{"get":"state"}' | ares_field adjustment)" = None ] && pass "a distance driven takes it away" || fail "after a distance: $(ask '{"get":"state"}' | ares_field adjustment)"
sleep 5.2
[ "$(ask '{"get":"state"}' | ares_field link)" = off ] && pass "5 s without a word: off" || fail "quiet: $(ask '{"get":"state"}' | ares_field link)"
# Grind by Sync: the machine's adjustment applied to the recipe of the last dose, by the Wendougee settings.
# One adjustment a dose: each below follows a dose of recipe 2, cut to 0.5 s here and set back after.
a2=$(ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; print([r for r in json.load(sys.stdin)["recipes"] if r["recipe_index"] == 2][0]["amount"])')
ask '{"do":"recipe","recipe":2,"field":"amount","value":500}' > /dev/null
dose() { until_still; ask '{"do":"grind","recipe":2}' > /dev/null; sleep 0.3; until_routine False; }
dose
rd() { ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; print([round(r["coarseness_um"]) for r in json.load(sys.stdin)["recipes"] if r["recipe_index"] == int(sys.argv[1])][0])' "$1"; }
adj_state() { ask '{"get":"state"}' | python3 -I -c 'import json, sys; a = json.load(sys.stdin)["ares"]; print(a["adjustment"]["state"] if a["adjustment"] else None, a["asking"]["id"] if a["asking"] else None)'; }
dr=$(ask '{"get":"state"}' | ares_field dose_recipe)
[ "$dr" = 2 ] && pass "a recipe's grind counted as a dose: recipe $dr, $(ask '{"get":"state"}' | ares_field doses) doses" || fail "no dose recipe: $dr"
[ "$(ask '{"get":"settings"}' | grind_field settings Wendougee.ApplyAdjustments)" = false ] && [ "$(ask '{"get":"settings"}' | grind_field settings Wendougee.StepTenthsUm)" = 10 ] \
	&& [ "$(ask '{"get":"settings"}' | grind_field settings Wendougee.AskAboveUm)" = 5 ] && [ "$(ask '{"get":"settings"}' | grind_field settings Wendougee.LinkEnabled)" = true ] \
	&& pass "the Wendougee settings' defaults: off, 1.0 µm a step, ask above 5 µm, the link on" || fail "the defaults: $(ask '{"get":"settings"}')"
[ "$(ask '{"do":"setting","key":"Wendougee.StepTenthsUm","value":0}' | field ok)" = False ] && [ "$(ask '{"do":"setting","key":"Wendougee.AskAboveUm","value":51}' | field ok)" = False ] \
	&& pass "a step of 0 and a limit past 50 µm are refused" || fail "a Wendougee setting out of range went"
r0=$(rd $dr)
# Agsa.AgsaUponRecipeChange off, as on the grinder: an applied change drives the discs all the same, at once.
python3 -I -c '
import sqlite3, sys
db = sqlite3.connect(sys.argv[1]); db.execute("DELETE FROM settings WHERE key = \"Agsa.AgsaUponRecipeChange\""); db.commit()
' $tree/var/lib/coffee/coffee.db
until_still; ask "{\"do\":\"distance\",\"um\":$r0}" > /dev/null; sleep 0.3; until_still
d0=$(ask '{"get":"state"}' | field distance_um)
ask '{"do":"ares","adjustment":{"direction":0,"size":3,"counter":10}}' > /dev/null
sleep 1.5; until_still
[ "$(adj_state)" = "shown None" ] && [ "$(rd $dr)" = "$r0" ] && within "$(ask '{"get":"state"}' | field distance_um)" $(python3 -I -c "print($d0 - 0.5, $d0 + 0.5)") \
	&& pass "apply off: shown, recipe $dr kept at $r0 µm, the discs not moved" || fail "apply off: $(adj_state), $(rd $dr) µm, at $(ask '{"get":"state"}' | field distance_um)"
ask '{"do":"setting","key":"Wendougee.ApplyAdjustments","value":true}' > /dev/null
dose
ask '{"do":"ares","adjustment":{"direction":0,"size":3,"counter":11}}' > /dev/null
[ "$(adj_state)" = "applied None" ] && [ "$(rd $dr)" = $((r0 - 3)) ] && pass "finer by 3, 3 µm, within the limit: applied, recipe $dr at $((r0 - 3)) µm" || fail "finer 3: $(adj_state), $(rd $dr) µm"
sleep 0.3; until_still
um=$(ask '{"get":"state"}' | field distance_um)
within "$um" $(python3 -I -c "print($r0 - 3.5, $r0 - 2.5)") && pass "and the discs driven there at once, with no grind and the setting off: $um µm" || fail "applied but not driven: at $um µm, $(ask '{"get":"state"}' | field move)"
dose
ask '{"do":"ares","adjustment":{"direction":1,"size":8,"counter":12}}' > /dev/null
set -- $(adj_state)
[ "$1" = asking ] && [ "$(rd $dr)" = $((r0 - 3)) ] && pass "coarser by 8, past the limit: it asks, nothing changed" || fail "coarser 8: $1 $2, $(rd $dr) µm"
[ "$(ask '{"do":"ares","answer":999,"apply":true}' | field ok)" = False ] && pass "an answer to another change is refused" || fail "answer 999 went"
ask "{\"do\":\"ares\",\"answer\":$2,\"apply\":false}" > /dev/null
[ "$(adj_state)" = "declined None" ] && [ "$(rd $dr)" = $((r0 - 3)) ] && pass "No: declined, the recipe kept" || fail "declined: $(adj_state), $(rd $dr) µm"
dose
ask '{"do":"ares","adjustment":{"direction":1,"size":4,"counter":13}}' > /dev/null
[ "$(adj_state)" = "applied None" ] && [ "$(rd $dr)" = $((r0 + 1)) ] && pass "coarser by 4: applied, recipe $dr at $((r0 + 1)) µm" || fail "coarser 4: $(adj_state), $(rd $dr) µm"
ask '{"do":"setting","key":"Wendougee.AskAboveUm","value":0}' > /dev/null
dose
ask '{"do":"ares","adjustment":{"direction":0,"size":1,"counter":14}}' > /dev/null
set -- $(adj_state)
[ "$1" = asking ] && pass "ask above 0: even 1 µm asks" || fail "ask above 0: $1"
ask "{\"do\":\"ares\",\"answer\":$2,\"apply\":true}" > /dev/null
[ "$(adj_state)" = "applied None" ] && [ "$(rd $dr)" = "$r0" ] && pass "Yes: applied, recipe $dr back at $r0 µm" || fail "yes: $(adj_state), $(rd $dr) µm"
ask '{"do":"setting","key":"Wendougee.AskAboveUm","value":50}' > /dev/null
dose
ask '{"do":"ares","adjustment":{"direction":0,"size":20,"counter":15}}' > /dev/null
set -- $(adj_state)
[ "$1" = asking ] && pass "20 µm finer, the machine's size past its most: it asks" || fail "20 µm finer: $1"
ask "{\"do\":\"ares\",\"answer\":$2,\"apply\":false}" > /dev/null
# The machine's size at its most, 16: it asks, however small the change, and the change is cut to the largest, 10 µm.
ask_field() { ask '{"get":"state"}' | python3 -I -c 'import json, sys; a = json.load(sys.stdin)["ares"]["asking"]; print(a.get(sys.argv[1]) if a else None)' "$1"; }
ask '{"do":"setting","key":"Wendougee.AskAboveUm","value":50}' > /dev/null
ask '{"do":"setting","key":"Wendougee.StepTenthsUm","value":1}' > /dev/null
dose
ask '{"do":"ares","adjustment":{"direction":1,"size":16,"counter":16}}' > /dev/null
[ "$(ask_field maxed)" = True ] && [ "$(ask_field to_um)" = $((r0 + 2)) ] && pass "16, 0.1 µm a step, 2 µm, within the limit: still asks, the shot far off" || fail "maxed: $(ask '{"get":"state"}' | ares_field adjustment)"
ask "{\"do\":\"ares\",\"answer\":$(ask_field id),\"apply\":false}" > /dev/null
ask '{"do":"setting","key":"Wendougee.StepTenthsUm","value":20}' > /dev/null
dose
ask '{"do":"setting","key":"Wendougee.AskAboveUm","value":5}' > /dev/null
ask '{"do":"ares","adjustment":{"direction":1,"size":8,"counter":17}}' > /dev/null
[ "$(ask_field cut_from_um)" = 16 ] && [ "$(ask_field to_um)" = $((r0 + 10)) ] && pass "8 steps at 2.0 µm, 16 µm, cut to the largest, 10 µm" || fail "cut: $(ask_field cut_from_um) $(ask_field to_um)"
ask "{\"do\":\"ares\",\"answer\":$(ask_field id),\"apply\":false}" > /dev/null
[ "$(ask '{"do":"setting","key":"Wendougee.MaxChangeUm","value":0}' | field ok)" = False ] && pass "a largest change of 0 is refused" || fail "Wendougee.MaxChangeUm 0 went"
# Every request recorded, and what became of it.
req=$(ask '{"get":"ares_requests","n":4}')
echo "$req" | python3 -I -c '
import json, sys
r = json.load(sys.stdin)["requests"]
assert len(r) == 4, r
assert r[-1] == {**r[-1], "answer": r[-1]["answer"], "state": "declined"}, r[-1]
assert r[-2]["counter"] == 17 and r[-2]["state"] == "asking" and r[-2]["change"]["cut_from_um"] == 16 and r[-2]["recipe"] > 0 and "distance_um" in r[-2], r[-2]
assert r[-4]["counter"] == 16 and r[-4]["change"]["maxed"] is True, r[-4]
' && pass "each request recorded with its recipe and distance, then its answer" || fail "the record: $req"
[ "$(wc -l < $tree/var/lib/coffee/wendougee-requests.jsonl)" -ge 12 ] && pass "in wendougee-requests.jsonl beside the database" || fail "the record's file: $(ls $tree/var/lib/coffee)"
# A change still asking lapses when a distance is set by hand: it was reckoned from the one before.
last_record() { python3 -I -c 'import json, sys; r = json.loads(open(sys.argv[1]).read().splitlines()[-1]); print(r.get("state"), r.get("why"))' $tree/var/lib/coffee/wendougee-requests.jsonl; }
dose
ask '{"do":"ares","adjustment":{"direction":1,"size":16,"counter":18}}' > /dev/null
[ "$(ask_field maxed)" = True ] || fail "no change asking before the hand's: $(ask '{"get":"state"}' | ares_field asking)"
ask "{\"do\":\"recipe\",\"recipe\":$dr,\"field\":\"coarseness\",\"value\":$(rd $dr)}" > /dev/null
[ "$(ask_field id)" = None ] && [ "$(last_record)" = "lapsed a distance was changed by hand" ] \
	&& pass "a recipe's distance set by hand: the change asking lapses, and is recorded so" || fail "by hand: $(ask_field id), $(last_record)"
# And when a new dose is ground: its shot is past. A routine that put out coffee is a dose, R451 its grind_id.
dose
ask '{"do":"ares","adjustment":{"direction":1,"size":16,"counter":19}}' > /dev/null
n0=$(ask '{"get":"state"}' | ares_field doses)
until_still; ask '{"do":"grind","recipe":2}' > /dev/null; sleep 0.5; until_routine False
set -- $(python3 -I -c 'import sqlite3, sys; print(*sqlite3.connect(sys.argv[1]).execute("SELECT grind_id, grind_successfull, recipe_index FROM grind_log ORDER BY grind_id DESC LIMIT 1").fetchone())' $tree/var/lib/coffee/coffee.db)
[ "$2" = 1 ] && [ "$(ask '{"get":"state"}' | ares_field doses)" = "$1" ] && [ "$1" -gt "$n0" ] && [ "$(ask '{"get":"state"}' | ares_field dose_recipe)" = 2 ] \
	&& pass "recipe 2 ground to its end: a dose, R451 its grind_id $1" || fail "the dose: row $*, doses $(ask '{"get":"state"}' | ares_field doses), before $n0; $(ask '{"get":"state"}' | python3 -I -c 'import json, sys; s = json.load(sys.stdin); print({k: s.get(k) for k in ("last_routine", "last_grind", "start_failed", "move", "target_um", "distance_um")})')"
[ "$(ask_field id)" = None ] && [ "$(last_record)" = "lapsed a new dose was ground" ] \
	&& pass "and the change asking lapses, recorded so" || fail "a new dose: $(ask_field id), $(last_record)"
ask '{"do":"setting","key":"Wendougee.ApplyAdjustments","value":false}' > /dev/null
ask '{"do":"setting","key":"Wendougee.AskAboveUm","value":5}' > /dev/null
ask '{"do":"setting","key":"Wendougee.StepTenthsUm","value":10}' > /dev/null
ask "{\"do\":\"recipe\",\"recipe\":2,\"field\":\"amount\",\"value\":$a2}" > /dev/null
ask '{"do":"ares","forget":true}' > /dev/null
[ "$(ask '{"get":"state"}' | ares_field paired)" = "" ] && pass "the Data S forgotten" || fail "forget: $(ask '{"get":"state"}' | ares_field paired)"

echo "-- Grind by Sync with a Bookoo scale, as coffee-bookoo says it"
bk() { ask '{"get":"state"}' | python3 -I -c 'import json, sys; b = json.loads(sys.stdin.readline())["bookoo"]; v = b; [v := v[k] if isinstance(v, dict) and k in v else None for k in sys.argv[1:]]; print(json.dumps(v) if isinstance(v, (dict, list)) else v)' "$@"; }
[ "$(bk link)" = off ] && [ "$(bk gbs)" = False ] && [ "$(bk scale)" = "" ] && pass "at first: no word from coffee-bookoo, no scale, Grind by Sync off" || fail "at first: $(ask '{"get":"state"}' | grind_field bookoo link)"
ask '{"do":"bookoo","link":"connected","weight_g":12.3,"timer_ms":4000,"battery":80,"brewing":true,"rssi":-50}' > /dev/null
[ "$(bk link)" = connected ] && [ "$(bk weight_g)" = 12.3 ] && [ "$(bk battery)" = 80 ] && [ "$(bk rssi)" = None ] \
	&& pass "connected, with the scale's weight and battery; a value it does not keep left out" || fail "connected: $(bk)"
ask '{"do":"bookoo","link":"disabled"}' > /dev/null
[ "$(bk link)" = disabled ] && pass "disabled: the scale's Grind by Sync off, the radio left alone" || fail "disabled: $(bk)"
ask '{"do":"bookoo","link":"away","weight_g":1}' > /dev/null
[ "$(bk link)" = away ] && [ "$(bk weight_g)" = None ] && pass "away: its values gone" || fail "away: $(bk)"
[ "$(ask '{"do":"bookoo","link":"lost"}' | field ok)" = False ] && pass "a link that is none of its five is refused" || fail "the link lost went"
ask '{"do":"bookoo","search":true}' > /dev/null
[ "$(bk search)" = True ] && pass "a search asked for, seen by coffee-bookoo" || fail "search: $(bk)"
ask '{"do":"bookoo","found":[{"address":"AA:BB:CC:DD:EE:01","type":1,"name":"BOOKOO_SC 7F01","rssi":-61},{"address":5}]}' > /dev/null
[ "$(bk found | python3 -I -c 'import json, sys; f = json.load(sys.stdin); print(len(f), f[0]["name"], f[0]["rssi"])')" = "1 BOOKOO_SC 7F01 -61" ] \
	&& pass "the scales found, one that is not one left out" || fail "found: $(bk found)"
[ "$(ask '{"do":"bookoo","pair":{"address":"aa:bb:cc:dd:ee:01","type":1,"name":"BOOKOO_SC 7F01"}}' | field ok)" = True ] && [ "$(bk scale)" = "AA:BB:CC:DD:EE:01 1 BOOKOO_SC 7F01" ] \
	&& [ "$(ask '{"get":"settings"}' | grind_field settings Bookoo.Scale)" = "AA:BB:CC:DD:EE:01 1 BOOKOO_SC 7F01" ] \
	&& pass "a scale paired: Bookoo.Scale, its address in capitals" || fail "pair: $(bk scale)"
[ "$(ask '{"do":"bookoo","pair":{"address":"AA:BB:CC:DD:EE","type":1,"name":"x"}}' | field ok)" = False ] \
	&& [ "$(ask '{"do":"setting","key":"Bookoo.Scale","value":"AA:BB:CC:DD:EE:01 3 x"}' | field ok)" = False ] \
	&& [ "$(bk scale)" = "AA:BB:CC:DD:EE:01 1 BOOKOO_SC 7F01" ] && pass "an address cut short and an address type 3 are refused, the scale kept" || fail "a bad scale: $(bk scale)"
ask '{"do":"bookoo","forget":true}' > /dev/null
[ "$(bk scale)" = "" ] && pass "the scale forgotten" || fail "forget: $(bk scale)"
[ "$(ask '{"get":"settings"}' | grind_field settings Bookoo.MaxChangeUm)" = 10 ] && [ "$(ask '{"do":"setting","key":"Bookoo.MaxChangeUm","value":51}' | field ok)" = False ] \
	&& pass "Bookoo.MaxChangeUm: 10 µm at first, past 50 refused" || fail "Bookoo.MaxChangeUm: $(ask '{"get":"settings"}' | grind_field settings Bookoo.MaxChangeUm)"
# A shot, from the paired scale unless a second argument names another; and whether a shot is taken at all.
shot_of() { echo "{\"do\":\"bookoo\",\"shot\":{\"brew_ms\":$1,\"weight_mg\":36000,\"end\":\"weight settled\",\"scale\":\"${2:-AA:BB:CC:DD:EE:01}\"}}"; }
[ "$(ask "$(shot_of 28000)" | field ok)" = False ] && pass "a shot with no scale paired is refused" || fail "a shot with none paired went"
ask '{"do":"bookoo","pair":{"address":"AA:BB:CC:DD:EE:01","type":1,"name":"BOOKOO_SC 7F01"}}' > /dev/null
shot_state() { ask "$(shot_of "$@")" | python3 -I -c 'import json, sys; g = json.loads(sys.stdin.readline())["gbs"]; print(g["state"], g.get("why", ""))'; }
[ "$(shot_state 28000)" = "ignored Grind by Sync with the scale is off" ] && pass "a shot with Grind by Sync off: ignored, said why" || fail "off: $(shot_state 28000)"
gbs_rd() { ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; r = [r for r in json.load(sys.stdin)["recipes"] if r["recipe_index"] == 2][0]; print(round(r["coarseness_um"]), json.loads(r["gbs_data"] or "{}").get("algo") is not None)'; }
until_still
# One source of Grind by Sync at a time: the scale's on turns the Data S's off, and the other way round.
ask '{"do":"setting","key":"Wendougee.ApplyAdjustments","value":true}' > /dev/null
ask '{"do":"setting","key":"Bookoo.GbsEnabled","value":true}' > /dev/null
[ "$(ask '{"get":"settings"}' | grind_field settings Wendougee.ApplyAdjustments)" = false ] && pass "the scale's Grind by Sync on: the Data S's adjustments off" || fail "both on: $(ask '{"get":"settings"}')"
ask '{"do":"setting","key":"Wendougee.ApplyAdjustments","value":true}' > /dev/null
[ "$(ask '{"get":"settings"}' | grind_field settings Bookoo.GbsEnabled)" = false ] && pass "  and the Data S's on: the scale's off" || fail "both on: $(ask '{"get":"settings"}')"
ask '{"do":"setting","key":"Wendougee.ApplyAdjustments","value":false}' > /dev/null
ask '{"do":"setting","key":"Bookoo.GbsEnabled","value":true}' > /dev/null
ask '{"do":"setting","key":"Bookoo.MaxChangeUm","value":1}' > /dev/null
ask '{"do":"recipe","recipe":2,"field":"coarseness","value":70}' > /dev/null
ask '{"do":"recipe","recipe":2,"field":"brew_time","value":25000}' > /dev/null
[ "$(ask '{"do":"recipe","recipe":2,"field":"gbs","value":true}' | field ok)" = True ] && [ "$(gbs_rd)" = "70 False" ] && pass "recipe 2's Grind by Sync on, its brew time 25 s" || fail "recipe 2: $(gbs_rd)"
# The screens' recipeHasStandardGbs and initializationValueString: each recipe's "gbs", and its start value.
gbs_of() { ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; r = {r["recipe_index"]: r for r in json.load(sys.stdin)["recipes"]}; print(r[1]["gbs"], r[2]["gbs"], json.loads(r[2]["gbs_data"] or "{}").get("start_um"), round(r[2]["coarseness_um"]))'; }
[ "$(gbs_of)" = "False True 70 70" ] && pass "  the recipes say it: recipe 2's on, from its own 70 µm; recipe 1's off" || fail "the recipes' gbs: $(gbs_of)"
[ "$(shot_state 28000)" = "ignored no recipe with Grind by Sync was ground for it" ] && pass "a shot before any dose: ignored" || fail "no dose: $(shot_state 28000)"
# The routine waited for to start, then to end, each within 15 s: on a loaded machine half a second is not enough.
until_still; g=$(ask '{"do":"grind","recipe":2}'); until_routine True; until_routine False
[ "$(bk pending recipe)" = 2 ] && pass "recipe 2 ground: its shot waited for, ground at $(bk pending dd_um) µm" || fail "pending: $(bk pending); the grind: $g; $(ask '{"get":"state"}' | python3 -I -c 'import json, sys; s = json.load(sys.stdin); print(s.get("last_routine"), s.get("last_grind"))')"
[ "$(shot_state 9000)" = "ignored 10 s or shorter" ] && [ "$(bk pending recipe)" = 2 ] && pass "a shot of 9 s: ignored, the dose still waiting" || fail "9 s: $(bk pending)"
# Only the paired scale's shots: another address's, or one that names none, is refused, and the dose still waits.
[ "$(ask "$(shot_of 35000 AA:BB:CC:DD:EE:02)" | field ok)" = False ] && [ "$(ask '{"do":"bookoo","shot":{"brew_ms":35000,"weight_mg":36000}}' | field ok)" = False ] \
	&& [ "$(ask "$(shot_of 9000 aa:bb:cc:dd:ee:01)" | field ok)" = True ] && [ "$(bk pending recipe)" = 2 ] \
	&& pass "a shot from another scale, or from none named, is refused, the dose still waiting; the paired one's in small letters is its own" || fail "a foreign shot: $(ask "$(shot_of 35000 AA:BB:CC:DD:EE:02)"), $(bk pending)"
# 35 s against 25 s: too slow, so coarser; the stock's rule moves it more than the 1 µm Bookoo.MaxChangeUm allows.
[ "$(shot_state 35000)" = "applied " ] && [ "$(gbs_rd)" = "71 True" ] && [ "$(bk pending)" = None ] && [ "$(bk last_shot to_um)" = 71 ] \
	&& pass "a shot of 35 s: recipe 2 coarser by the 1 µm allowed, $(bk last_shot rule_um) µm by the rule, its state kept" || fail "35 s: $(bk last_shot), $(gbs_rd)"
amount_of() { ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; print([r for r in json.load(sys.stdin)["recipes"] if r["recipe_index"] == 2][0]["amount"])'; }
[ "$(amount_of)" -lt 6438 ] && pass "  its grind time with it, by time: $(amount_of) ms from 6438, the stock's self-adjusting grind time" || fail "its time: $(amount_of)"
[ "$(shot_state 35000)" = "ignored no recipe with Grind by Sync was ground for it" ] && [ "$(gbs_rd)" = "71 True" ] && pass "a second shot on the same dose: ignored, the recipe left as it was" || fail "a second shot: $(bk last_shot), $(gbs_rd)"
[ "$(wc -l < $tree/var/lib/coffee/bookoo-shots.jsonl)" -ge 5 ] && pass "every shot a line of bookoo-shots.jsonl" || fail "the shots' record: $(cat $tree/var/lib/coffee/bookoo-shots.jsonl)"
[ "$(ask '{"do":"bookoo","shot":{"brew_ms":-1,"weight_mg":1}}' | field ok)" = False ] && [ "$(ask '{"do":"recipe","recipe":2,"field":"gbs","value":1}' | field ok)" = False ] \
	&& pass "a shot of -1 ms and a recipe's Grind by Sync of 1 are refused" || fail "a bad shot or gbs went"
ask '{"do":"setting","key":"Bookoo.GbsEnabled","value":false}' > /dev/null
[ "$(gbs_of | cut -d' ' -f2)" = False ] && pass "the scale's off: no recipe has Grind by Sync for the screens" || fail "scale off: $(gbs_of)"
ask '{"do":"setting","key":"Bookoo.GbsEnabled","value":true}' > /dev/null
ask '{"do":"recipe","recipe":2,"field":"gbs","value":false}' > /dev/null
[ "$(gbs_rd)" = "71 False" ] && pass "recipe 2's Grind by Sync off: its state gone" || fail "gbs off: $(gbs_rd)"
[ "$(ask '{"do":"recipe","recipe":2,"field":"gbs","value":true,"start":"current"}' | field ok)" = True ] \
	&& [ "$(gbs_of | awk '{print ($3 == $4)}')" = 1 ] && pass "  on from Current DD: the discs' distance, $(gbs_of | cut -d' ' -f4) µm, the recipe's and its start" || fail "current: $(gbs_of)"
[ "$(ask '{"do":"recipe","recipe":2,"field":"gbs","value":true,"start":"auto"}' | field ok)" = False ] && pass "  a start of auto is refused" || fail "start auto went"
ask '{"do":"recipe","recipe":2,"field":"gbs","value":false}' > /dev/null
ask '{"do":"recipe","recipe":2,"field":"coarseness","value":70}' > /dev/null
ask '{"do":"recipe","recipe":2,"field":"amount","value":6438}' > /dev/null
ask '{"do":"setting","key":"Bookoo.GbsEnabled","value":false}' > /dev/null
ask '{"do":"setting","key":"Bookoo.MaxChangeUm","value":10}' > /dev/null
ask '{"do":"bookoo","forget":true}' > /dev/null
sleep 5.2
[ "$(bk link)" = off ] && pass "5 s without a word from coffee-bookoo: off" || fail "quiet: $(bk link)"

echo "-- a recipe's time adjusted to where the discs are"
[ "$(ask '{"do":"setting","key":"Grinding.AdjustTimeForCustomDd","value":"yes"}' | field ok)" = False ] && pass "Grinding.AdjustTimeForCustomDd takes only true or false" || fail "Grinding.AdjustTimeForCustomDd took yes"
[ "$(ask '{"do":"setting","key":"Grinding.AdjustTimeForCustomDd","value":true}' | field ok)" = True ] && [ "$(ask '{"get":"settings"}' | grind_field settings Grinding.AdjustTimeForCustomDd)" = true ] \
	&& pass "and is written" || fail "Grinding.AdjustTimeForCustomDd: $(ask '{"get":"settings"}')"
# 0.2 µm from recipe 2's 70 µm, within the stock's 0.4: its grind drives nothing first, and starts at 69.8 µm.
# The Wendougee checks' last change applied may still be driving the discs there.
until_still; ask '{"do":"distance","um":69.8}' > /dev/null; sleep 0.3; until_still
# Its grind by time, and the time the controller was given, against adjustTime's for the distance read.
time_given() {
	ask '{"do":"grind","recipe":2}' > /dev/null
	for w in $(seq 1 40); do [ "$(ask '{"get":"state"}' | grind_field grind state)" = GbtGrind ] && break; sleep 0.25; done
	s=$(ask '{"get":"state"}')
	echo "$(echo "$s" | grind_field grind grind_time_s) $(echo "$s" | field distance_um)"
	ask '{"do":"stop"}' > /dev/null; until_routine False
}
set -- $(time_given)
want=$(python3 -I -c '
import math, sys
v = lambda um: math.fma(um, 0.0022017, 1.0)
dum = math.floor(float(sys.argv[1]) * 10 + 0.5)
print(math.floor(v(70 * 10 * 0.1) / v(dum * 0.1) * (6438 * 0.001) * 1000 + 0.5) / 1000)' "$2")
awk "BEGIN{exit !($1 == $want && $1 != 6.438)}" && pass "with it on, recipe 2, 6.438 s at 70 µm, grinds $1 s at $2 µm, adjustTime's $want s" || fail "with it on: $1 s at $2 µm, adjustTime gives $want s"
ask '{"do":"setting","key":"Grinding.AdjustTimeForCustomDd","value":false}' > /dev/null
set -- $(time_given)
[ "$1" = 6.438 ] && pass "off, its own 6.438 s at $2 µm" || fail "with it off: $1 s at $2 µm"

echo "-- the alerts"
# The alert of a type in the state: its field F, or None when it is not there.
alert() { ask '{"get":"state"}' | python3 -I -c 'import json, sys; a = [a for a in json.loads(sys.stdin.readline())["alerts"] if a["type"] == sys.argv[1]]; print(a[0][sys.argv[2]] if a else None)' "$1" "$2"; }
[ "$(alert Ntc1Failed uuid)" = "{ntc1}" ] && [ "$(alert Ntc1Failed time)" = "2026-11-02T08:01:00Z" ] && [ "$(alert UnreliableGbwOperation uuid)" = "{gbw}" ] \
	&& [ "$(alert Ntc2Failed uuid)" = None ] && pass "at its start, the alerts the stock's log left active, its revoked one not" || fail "loaded: $(ask '{"get":"state"}' | field alerts)"
[ "$(ask '{"get":"state"}' | field alert_urgency)" = 2 ] && pass "the urgency of the highest, NTC1's Normal" || fail "urgency: $(ask '{"get":"state"}' | field alert_urgency)"
[ "$(ask '{"do":"acknowledge","uuid":"{ntc1}"}' | field ok)" = True ] && [ "$(alert Ntc1Failed acknowledged)" = True ] \
	&& [ "$(ask '{"get":"state"}' | field alert_urgency)" = 1 ] && pass "one acknowledged by its uuid: listed still, out of the urgency" || fail "acknowledge one: $(ask '{"get":"state"}' | field alerts)"
[ "$(ask '{"do":"acknowledge","uuid":"{ntc1}"}' | field ok)" = False ] && pass "acknowledged twice: refused" || fail "acknowledged twice"
[ "$(ask '{"do":"acknowledge","uuid":"{nothing}"}' | field ok)" = False ] && pass "an alert not active: refused" || fail "acknowledged an alert not there"
[ "$(ask '{"do":"acknowledge","uuid":"{gbw}"}' | field ok)" = True ] && [ "$(alert UnreliableGbwOperation uuid)" = None ] \
	&& pass "an AutoRemove alert acknowledged is revoked" || fail "Unreliable GbW: $(ask '{"get":"state"}' | field alerts)"
ask '{"get":"alert_history"}' | python3 -I -c '
import json, sys
g = json.loads(sys.stdin.readline())["groups"]
assert [x["type"] for x in g] == ["Ntc2Failed", "UnreliableGbwOperation", "Ntc1Failed"], g
assert g[2]["alerts"] == [{"type": "Ntc1Failed", "uuid": "{ntc1}", "time": "2026-11-02T08:01:00Z"}] and not g[2]["skipped"], g
' && pass "the history: each raise, by type, the newest first" || fail "history: $(ask '{"get":"alert_history"}')"
[ "$(ask '{"do":"acknowledge"}' | field ok)" = True ] && [ "$(ask '{"get":"state"}' | field alert_urgency)" = 0 ] \
	&& pass "Acknowledge All: nothing left in the urgency" || fail "acknowledge all: $(ask '{"get":"state"}' | field alerts)"
[ "$(ask '{"do":"setting","key":"Cloud.InternetAlertPopupAccepted","value":true}' | field ok)" = True ] \
	&& pass "Do not show again's setting is written" || fail "Cloud.InternetAlertPopupAccepted"
echo "-- the menus' settings and the clock"
s=$(ask '{"get":"settings"}')
echo "$s" | python3 -I -c '
import json, sys
s = json.loads(sys.stdin.readline())["settings"]
assert s["System.Brightness.Backlight"] == "7" and s["Standby.ActivationTimeSec"] == "300" and s["timezoneId"] == "UTC", s
assert s["Standby.LedEnabled"] == "true" and s["Standby.LedColorRgb"] == "#7f7f7f" and "System.Language" not in s, s
' && pass "the stock's defaults for the settings not stored: backlight 7, standby 300 s, UTC; no language" || fail "defaults: $s"
[ "$(ask '{"do":"setting","key":"System.Brightness.Backlight","value":5}' | field ok)" = True ] && [ "$(ask '{"get":"settings"}' | grind_field settings System.Brightness.Backlight)" = 5 ] \
	&& pass "the backlight's level is written" || fail "backlight 5"
[ "$(ask '{"do":"setting","key":"System.Brightness.Backlight","value":8}' | field ok)" = False ] && pass "a level over 7 is refused" || fail "backlight 8 went"
[ "$(ask '{"do":"setting","key":"Standby.ActivationTimeSec","value":400}' | field ok)" = False ] && pass "a standby time not one of the stock's five is refused" || fail "standby 400 s went"
[ "$(ask '{"do":"setting","key":"System.Language","value":"en_US"}' | field ok)" = False ] && pass "a language is refused, even English: ours has no such setting" || fail "System.Language went"
[ "$(ask '{"do":"setting","key":"Standby.LedColorRgb","value":"red"}' | field ok)" = False ] && pass "a colour not #rrggbb is refused" || fail "red went"
[ "$(ask '{"do":"setting","key":"timezoneId","value":"../etc/passwd"}' | field ok)" = False ] && pass "a time zone that is a path out is refused" || fail "a path went as a zone"
mkdir -p $tree/usr/share/zoneinfo/Europe $tree/etc
printf '# made up\nCH\t+4723+00832\tEurope/Zurich\nDE\t+5230+01322\tEurope/Berlin\tmost of Germany\n' > $tree/usr/share/zoneinfo/zone.tab
: > $tree/usr/share/zoneinfo/Europe/Zurich
[ "$(ask '{"get":"time_zones"}' | python3 -I -c 'import json, sys; print(json.loads(sys.stdin.readline())["ids"])')" = "['Europe/Berlin', 'Europe/Zurich', 'UTC']" ] \
	&& pass "the time zones: zone.tab's, sorted, with UTC" || fail "zones: $(ask '{"get":"time_zones"}')"
[ "$(ask '{"do":"setting","key":"timezoneId","value":"Europe/Zurich"}' | field ok)" = True ] && [ "$(readlink $tree/run/localtime)" = /usr/share/zoneinfo/Europe/Zurich ] \
	&& pass "a zone set points /run/localtime, which /etc/localtime is, at it" || fail "localtime: $(readlink $tree/run/localtime)"
[ "$(ask '{"get":"clock"}' | field zone)" = Europe/Zurich ] && pass "the clock says its zone" || fail "clock: $(ask '{"get":"clock"}')"
[ "$(ask '{"do":"clock","datetime":"2027-01-02T03:04"}' | field ok)" = True ] && pass "a date and time are taken (on the made-up board, not set)" || fail "clock refused"
[ "$(ask '{"do":"clock","datetime":"2027-02-30T03:04"}' | field ok)" = False ] && pass "the 30th of February is refused" || fail "30 February went"
[ "$(ask '{"do":"clock","datetime":"tomorrow"}' | field ok)" = False ] && pass "and a datetime not YYYY-MM-DDTHH:MM" || fail "tomorrow went"
[ "$(ask '{"do":"setting","key":"Gbw.Sensitivity","value":"Loud"}' | field ok)" = False ] && pass "a device setting is checked by the devices' code: Loud refused" || fail "Gbw.Sensitivity Loud went"
echo "-- the panel's Wi-Fi"
wifi() { python3 -I -c 'import json, sys; print(json.load(open(sys.argv[1])).get(sys.argv[2]))' $tree/var/lib/coffee/wifiConfig.json "$1"; }
[ "$(ask '{"get":"network"}' | field ok)" = True ] && pass "the network's state is answered" || fail "network: $(ask '{"get":"network"}')"
[ "$(ask '{"do":"wifi_connect","ssid":"","password":"x"}' | field ok)" = False ] && pass "a network with no name is refused" || fail "an empty SSID went"
[ "$(ask '{"do":"wifi_connect","ssid":"Home","password":"secret-1"}' | field ok)" = True ] && [ "$(wifi mode)" = Sta ] && [ "$(wifi staSsid)" = Home ] \
	&& [ "$(stat -c %a $tree/var/lib/coffee/wifiConfig.json)" = 600 ] && pass "a network joined: ours written, mode Sta, 0600" || fail "connect: $(cat $tree/var/lib/coffee/wifiConfig.json)"
ask '{"get":"network"}' | grep -q secret-1 && fail "the network's state gives the password" || pass "the network's state never gives the password"
[ "$(ask '{"get":"network"}' | field sta_ssid)" = Home ] && pass "and names the station's network" || fail "network: $(ask '{"get":"network"}')"
[ "$(ask '{"do":"wifi_enabled","on":false}' | field ok)" = True ] && [ "$(wifi mode)" = Off ] && [ "$(ask '{"get":"settings"}' | grind_field settings Wifi.Mode)" = 2 ] \
	&& pass "the Wi-Fi off: mode Off, Station kept as Wifi.Mode 2" || fail "off: $(cat $tree/var/lib/coffee/wifiConfig.json)"
[ "$(ask '{"get":"network"}' | field enabled)" = False ] && pass "and the state says it is off" || fail "enabled: $(ask '{"get":"network"}')"
[ "$(ask '{"do":"wifi_enabled","on":true}' | field ok)" = True ] && [ "$(wifi mode)" = Sta ] && pass "on again: Station again" || fail "on: $(cat $tree/var/lib/coffee/wifiConfig.json)"
[ "$(ask '{"do":"wifi_reset"}' | field ok)" = True ] && [ "$(wifi mode)" = Off ] && [ "$(wifi staSsid)" = "" ] && [ "$(wifi staPassword)" = "" ] \
	&& [ "$(ask '{"get":"settings"}' | grind_field settings Wifi.Mode)" = 1 ] && pass "a reset: off, the station forgotten, Accesspoint next" || fail "reset: $(cat $tree/var/lib/coffee/wifiConfig.json)"
[ "$(ask '{"do":"wifi_enabled","on":true}' | field ok)" = True ] && [ "$(wifi mode)" = Ap ] && pass "on after a reset: the access point" || fail "on after reset: $(cat $tree/var/lib/coffee/wifiConfig.json)"
[ "$(ask '{"do":"wifi_scan","on":true}' | field ok)" = True ] && pass "a scan is taken (not run on the made-up board)" || fail "scan refused"
d=$(ask '{"get":"network_diagnosis"}')
[ "$(echo "$d" | field ok)" = True ] && echo "$d" | grep -q '"from_user":true' && ! echo "$d" | grep -q cloud \
	&& pass "the diagnosis: the clock set by a user, no cloud" || fail "diagnosis: $d"
echo "-- the Dial-In wizard's special recipe"
[ "$(ask '{"do":"special_recipe","mode":"ByTime","weight_mg":500}' | field ok)" = False ] && pass "a special recipe under 1 g is refused" || fail "0.5 g went"
[ "$(ask '{"do":"special_recipe","mode":"Manually","weight_mg":18000}' | field ok)" = False ] && pass "and one by hand" || fail "Manually went"
[ "$(ask '{"do":"special_recipe","mode":"ByTime","weight_mg":18000}' | field ok)" = True ] && ask '{"get":"state"}' | grep -q '"special_recipe":{"amount":[0-9.]*,"mode":"ByTime"}' \
	&& pass "set: the state names it" || fail "special: $(ask '{"get":"state"}' | field special_recipe)"
[ "$(ask '{"do":"special_recipe","clear":true}' | field ok)" = True ] && ask '{"get":"state"}' | grep -q '"special_recipe":null' && pass "cleared" || fail "clear: $(ask '{"get":"state"}' | field special_recipe)"
[ "$(ask '{"do":"login","password":""}' | field ok)" = False ] && [ "$(ask '{"get":"state"}' | python3 -I -c 'import json, sys; print("access" in json.loads(sys.stdin.readline()))')" = False ] \
	&& pass "no panel sign-in: a login is not a request, the state names no role" || fail "a panel login answered"
echo "-- portafilter management and info"
scan_state() { ask '{"get":"state"}' | python3 -I -c 'import json, sys; s = json.loads(sys.stdin.readline())["portafilter"]; print(s["scan"]["state"], s["scan"]["weight_mg"], s["index"])'; }
until_scanned() { for w in $(seq 1 40); do case "$(scan_state)" in Succeeded*|Failed*) return 0;; esac; sleep 0.25; done; return 1; }
pfs() { ask '{"get":"portafilters"}' | python3 -I -c 'import json, sys; print([[p[k] for k in sys.argv[1:]] for p in json.loads(sys.stdin.readline())["portafilters"]])' "$@"; }
edit() { ask "$1" | python3 -I -c 'import json, sys; a = json.loads(sys.stdin.readline()); print(a["result"], a.get("overlap_mask", ""))'; }
[ "$(ask '{"do":"portafilter_scan","on":true}' | field ok)" = True ] && [ "$(scan_state)" = "Scanning 0 -1" ] \
	&& pass "a scan starts with its weight at 0 (startWeightScan), no portafilter detected" || fail "the scan's start: $(scan_state)"
echo 300 > $tree/grams
until_scanned || true
set -- $(scan_state)
[ "$1" = Succeeded ] && within "$2" 295000 305000 && pass "300 g put on: the scan succeeds 2 s after the rise, with $2 mg" || fail "the scan: $*"
echo 0 > $tree/grams
sleep 1.5
ask '{"do":"portafilter_scan","on":false}' > /dev/null
[ "$(scan_state | cut -d' ' -f1)" = Idle ] && pass "stopped, it is idle" || fail "the stop: $(scan_state)"
ask '{"do":"portafilter_scan","on":true}' > /dev/null
echo 1200 > $tree/grams
until_scanned || true
set -- $(scan_state)
[ "$1" = Failed ] && pass "a rise of 1200 g fails the scan: no portafilter weighs 1000 g or more" || fail "the 1200 g scan: $*"
echo 0 > $tree/grams
sleep 1.5
ask '{"do":"portafilter_scan","on":false}' > /dev/null
[ "$(ask '{"do":"portafilter_scan","on":"yes"}' | field ok)" = False ] && pass "a scan without on true or false is refused" || fail "on yes went"
[ "$(edit '{"do":"portafilter","action":"add","weight_mg":300400}')" = "Success " ] && [ "$(pfs weight_mg weight_tolerance_mg recipe_index)" = "[[520000, 3000, 1], [610000, 3000, 2], [300000, 2000, None]]" ] \
	&& pass "a new portafilter: its weight in whole grams, 300.4 g as 300 g, its tolerance 2 g, no recipe" || fail "the add: $(pfs weight_mg weight_tolerance_mg recipe_index)"
[ "$(edit '{"do":"portafilter","action":"add","weight_mg":521000}')" = "RangeOverlap 1" ] && [ "$(pfs weight_mg | tr -cd , | wc -c)" = 2 ] \
	&& pass "521 g overlaps portafilter 1, 520 g ± 3: RangeOverlap, its mask 1, nothing added" || fail "the overlap: $(pfs weight_mg)"
for g in 100000 200000 400000; do edit "{\"do\":\"portafilter\",\"action\":\"add\",\"weight_mg\":$g}" > /dev/null || true; done
[ "$(edit '{"do":"portafilter","action":"add","weight_mg":800000}')" = "PortafiltersExhausted " ] && [ "$(pfs weight_mg | tr -cd , | wc -c)" = 5 ] \
	&& pass "a seventh is refused: PortafiltersExhausted, at most 6" || fail "the seventh: $(pfs weight_mg)"
[ "$(edit '{"do":"portafilter","action":"tolerance","index":0,"tolerance_mg":400}')" = "UnspecifiedError " ] && pass "a tolerance under 0.5 g is refused" || fail "a tolerance of 0.4 g went"
[ "$(edit '{"do":"portafilter","action":"tolerance","index":2,"tolerance_mg":5000}')" = "Success " ] && [ "$(pfs weight_tolerance_mg)" = "[[3000], [3000], [5000], [2000], [2000], [2000]]" ] \
	&& pass "the third's tolerance set to 5 g" || fail "the tolerance: $(pfs weight_tolerance_mg)"
[ "$(edit '{"do":"portafilter","action":"weight","index":2,"weight_mg":517000}')" = "RangeOverlap 1" ] && [ "$(pfs weight_mg | cut -d, -f3)" = " [300000]" ] \
	&& pass "its weight to 517 g overlaps portafilter 1: refused, its weight kept" || fail "the weight overlap: $(pfs weight_mg)"
[ "$(edit '{"do":"portafilter","action":"weight","index":2,"weight_mg":250400}')" = "Success " ] && [ "$(pfs weight_mg | cut -d, -f3)" = " [250400]" ] \
	&& pass "to 250.4 g it is set, as the stock's, not rounded" || fail "the weight: $(pfs weight_mg)"
[ "$(edit '{"do":"portafilter","action":"weight","index":9,"weight_mg":250000}')" = "UnspecifiedError " ] && pass "a portafilter that is not there is refused" || fail "index 9 went"
[ "$(edit '{"do":"portafilter","action":"delete","index":5}')" = "Success " ] && [ "$(pfs weight_mg)" = "[[520000], [610000], [250400], [100000], [200000]]" ] \
	&& pass "the sixth deleted" || fail "the delete: $(pfs weight_mg)"
[ "$(ask '{"do":"portafilter_mask","recipe":1,"mask":6}' | field ok)" = True ] && [ "$(pfs recipe_index)" = "[[None], [1], [1], [None], [None]]" ] \
	&& pass "recipe 1's mask 6: portafilters 2 and 3 its, portafilter 1 no longer" || fail "the mask: $(pfs recipe_index)"
[ "$(ask '{"do":"portafilter_mask","recipe":99,"mask":1}' | field ok)" = False ] && [ "$(pfs recipe_index)" = "[[None], [1], [1], [None], [None]]" ] \
	&& pass "a recipe that is not there is refused" || fail "recipe 99's mask went: $(pfs recipe_index)"
mkdir -p $tree/proc/device-tree/hde $tree/usr/share/coffee
printf '35:65:9A\0' > $tree/proc/device-tree/hde/sernr
printf 'Our notes.\n' > $tree/usr/share/coffee/release-notes.txt
i=$(ask '{"get":"info"}')
[ "$(echo "$i" | field hmi_sn)" = 35659A ] && pass "HMI SN: the device tree's sernr up to its NUL, its colons taken out" || fail "the HMI SN: $i"
echo "$i" | field software_version | grep -Eq '^V00\.01-[0-9]{8}$' && pass "the software version in the stock's form: $(echo "$i" | field software_version)" || fail "the version: $i"
[ "$(echo "$i" | field release_notes)" = "Our notes." ] && pass "the release notes, from the file that comes with the image" || fail "the notes: $i"
rm $tree/proc/device-tree/hde/sernr $tree/usr/share/coffee/release-notes.txt
i=$(ask '{"get":"info"}')
[ -z "$(echo "$i" | field hmi_sn)" ] && [ -z "$(echo "$i" | field release_notes)" ] && pass "without them: no HMI SN, no notes" || fail "without them: $i"
# The web app's certificate's fingerprint, as coffee-app writes it; none, or one that is not 32 hex pairs, is none.
fp=$(python3 -I -c 'print(":".join("%02X" % b for b in range(0xA0, 0xC0)))')
[ -z "$(echo "$i" | field certificate_sha256)" ] && pass "no certificate's fingerprint: none" || fail "the fingerprint with none: $i"
mkdir -p $tree/data/coffee-app; echo "$fp" > $tree/data/coffee-app/web.sha256
[ "$(ask '{"get":"info"}' | field certificate_sha256)" = "$fp" ] && pass "the web certificate's SHA-256, from coffee-app's web.sha256" || fail "the fingerprint: $(ask '{"get":"info"}')"
for bad in "$(echo "$fp" | tr 'A-F' 'a-f')" "${fp%:*}" "$(echo "$fp" | tr ':' '-')" "-----BEGIN PRIVATE KEY-----"; do
	echo "$bad" > $tree/data/coffee-app/web.sha256
	[ -z "$(ask '{"get":"info"}' | field certificate_sha256)" ] || fail "a fingerprint not in its form was given: $bad"
done
pass "  one in small letters, one pair short, with dashes, or anything else: none"
rm -r $tree/data/coffee-app
echo "-- the update"
upd() { ask '{"get":"state"}' | python3 -I -c 'import json, sys; s = json.loads(sys.stdin.readline()); print(s["update"]["available"], "NewFirmwareUpdateAvailable" in [a["type"] for a in s["alerts"]], (s["update"]["state"] or {}).get("state"))'; }
mkdir -p $tree/run/coffee-update $tree/usr/bin
printf '#!/bin/sh\necho "$*" >> %s/update.calls\necho "{\\"ok\\":true,\\"message\\":\\"Upload successful!\\"}"\n' $tree > $tree/usr/bin/coffee-update
chmod +x $tree/usr/bin/coffee-update
[ "$(upd)" = "None False None" ] && pass "none staged: nothing offered, no alert" || fail "none staged: $(upd)"
ask '{"do":"update"}' > /tmp/answer.txt && fail "an update with none staged went" || pass "an update with none staged is refused: $(field error < /tmp/answer.txt)"
ask '{"get":"info"}' | field software_version > $tree/run/coffee-update/available.version
sleep 1.3
[ "$(upd)" = "None False None" ] && pass "a package of our own version staged: not offered" || fail "our own version: $(upd)"
echo V00.01-20991231 > $tree/run/coffee-update/available.version
sleep 1.3
[ "$(upd)" = "V00.01-20991231 True None" ] && pass "a newer one staged: offered, and NewFirmwareUpdateAvailable raised" || fail "a newer one: $(upd)"
ask '{"do":"grind","seconds":3}' > /dev/null; sleep 0.3
ask '{"do":"update"}' > /tmp/answer.txt && fail "an update while grinding went" || pass "an update while grinding is refused: $(field error < /tmp/answer.txt)"
ask '{"do":"stop"}' > /dev/null; wait_idle
[ ! -e $tree/update.calls ] && pass "  coffee-update was not called" || fail "coffee-update was called: $(cat $tree/update.calls)"
[ "$(ask '{"do":"update"}' | field ok)" = True ] && [ "$(cat $tree/update.calls)" = install-staged ] \
	&& pass "between grinds: coffee-update install-staged" || fail "the update: $(cat $tree/update.calls 2>&1)"
printf '{"state":"UNPACK_ROOTFS","progress":0,"errorReason":"","timeout":300}\n' > $tree/run/coffee-update/state.json
rm $tree/run/coffee-update/available.version
sleep 1.3
[ "$(upd)" = "None False UNPACK_ROOTFS" ] && pass "coffee-update's state in the state; none staged now: the alert revoked" || fail "after: $(upd)"
# The upload's watchdog: an upload whose state changes every 2 s for 14 s is never cut; one that stops is, 10 s on.
for p in 0 10 20 30 40 50 60 70; do
	printf '{"state":"UPLOAD_IN_PROGRESS","progress":%s,"errorReason":"","timeout":0}\n' $p > $tree/run/coffee-update/state.json
	sleep 2
done
[ "$(upd)" = "None False UPLOAD_IN_PROGRESS" ] && pass "an upload that goes on for 16 s is not cut" || fail "a going upload: $(upd)"
for w in $(seq 1 30); do [ "$(upd)" = "None False TIMEOUT" ] && break; sleep 0.5; done
[ "$(upd)" = "None False TIMEOUT" ] && [ ! -e $tree/run/coffee-update/state.json ] && [ "$w" -ge 12 ] \
	&& pass "one that stops: TIMEOUT 10 s on, its state file removed, as the stock's watchdog" || fail "a stopped upload: $(upd), after $w half seconds"
ask '{"get":"state"}' | python3 -I -c 'import json, sys; print(json.loads(sys.stdin.readline())["update"]["state"]["errorReason"])' | grep -qx 'Timeout during upload!' \
	&& pass "  its reason the stock's: Timeout during upload!" || fail "the reason"
printf '{"state":"UPLOAD_STARTED","progress":0,"errorReason":"","timeout":0}\n' > $tree/run/coffee-update/state.json
sleep 1.3
[ "$(upd)" = "None False UPLOAD_STARTED" ] && pass "  a new upload's state takes its place" || fail "a new upload: $(upd)"
rm $tree/run/coffee-update/state.json
echo "-- the factory reset"
ask '{"do":"grind","seconds":3}' > /dev/null; sleep 0.3
ask '{"do":"factory_reset"}' > /tmp/answer.txt && fail "a factory reset while grinding went" || pass "a factory reset while grinding is refused: $(field error < /tmp/answer.txt)"
ask '{"do":"stop"}' > /dev/null; wait_idle
[ "$(ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; print(len(json.loads(sys.stdin.readline())["recipes"]))')" = 3 ] && [ "$(pfs weight_mg | tr -cd , | wc -c)" = 4 ] \
	&& pass "  and nothing of it was done: the recipes and portafilters as they were" || fail "the refused reset changed something: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"factory_reset"}' | field ok)" = True ] && pass "between grinds it is done" || fail "the factory reset was refused"
ask '{"get":"recipes"}' | python3 -I -c '
import json, sys
r = json.loads(sys.stdin.readline())["recipes"]
assert [x["recipe_index"] for x in r] == [1, 2, 3, 4, 5, 6], r
assert [x["active"] for x in r] == [1, 1, 0, 0, 0, 0], r
assert [(x["mode"], x["amount"], x["type"], x["icon"], x["coarseness_um"]) for x in r] == [
    ("ByWeight", 12000, "SingleShot", "SinglePortafilter", 100), ("ByWeight", 18000, "DoubleShot", "DoublePortafilter", 100),
    ("ByTime", 10000, "SingleShot", "SinglePortafilter", 100), ("ByTime", 3000, "SingleShot", "SinglePortafilter", 50),
    ("ByTime", 3000, "SingleShot", "SinglePortafilter", 50), ("ByTime", 3000, "SingleShot", "SinglePortafilter", 50)], r
assert r[0]["uuid"] == "404081d9-ce7b-40b6-8dff-5a24340582c2" and all(x["brew_time_ms"] == 24000 and x["brew_weight_mg"] == 48000 for x in r), r
' && pass "the E64 WS's six factory recipes: 12 and 18 g by weight, active; four by time, not" || fail "the recipes: $(ask '{"get":"recipes"}')"
[ "$(pfs weight_mg)" = "[]" ] && pass "no portafilters" || fail "portafilters left: $(pfs weight_mg)"
ask '{"get":"settings"}' | python3 -I -c '
import json, sys
s = json.loads(sys.stdin.readline())["settings"]
assert "System.Language" not in s, s
assert "Coffee.ImportedFromStock" in s and "Coffee.SchemaVersion" in s, "ours lost: the stock data would be taken again"
assert not any(k.startswith(("Wifi.", "Role.")) for k in s), s
' && python3 -I -c '
import sqlite3, sys
stored = [k for (k,) in sqlite3.connect(sys.argv[1]).execute("SELECT key FROM settings")]
assert not any(k.startswith(("Grinding.", "Wifi.", "Role.")) for k in stored), stored
' $tree/var/lib/coffee/coffee.db && pass "the settings: none, not even the stock's System.Language, none of the grinding, Wi-Fi or roles stored; ours kept, so the stock's data is not taken again" || fail "settings: $(ask '{"get":"settings"}')"
[ "$(ask '{"get":"grinds","n":5}' | field grinds)" = "[]" ] && pass "the grind log emptied" || fail "grinds left"
[ "$(ask '{"get":"alert_history"}' | field groups)" = "[]" ] && [ "$(ask '{"get":"state"}' | field alerts)" = "[]" ] \
	&& pass "the alert log emptied, and the alerts read again from it" || fail "alerts left: $(ask '{"get":"alert_history"}')"
[ "$(ask_db 'SELECT group_concat(event_type_id) FROM event_log')" = "('9',)" ] && pass "the event log emptied, then the FactoryReset event (9) logged" || fail "events: $(ask_db 'SELECT group_concat(event_type_id) FROM event_log')"
ask '{"get":"counters"}' | grep -q '"motorRunsCount":1[3-9][0-9]' && [ "$(ask_db 'SELECT count(*) FROM machine_config')" != "(0,)" ] \
	&& pass "the counters and the machine configuration kept" || fail "counters or machine configuration lost"
kill -TERM $program; wait $program || true
unsims

echo "-- the stock's limits on a distance"
board; feed; sims; sleep 0.3
$build/coffee-control --root $tree --socket /run/control.sock --seconds 40 > /tmp/control.txt & program=$!
sleep 1
s=$(ask '{"get":"state"}')
[ "$(echo "$s" | field dd_limits_um)" = "[5, 391]" ] && pass "the stock's limits, 5 to 391 µm" || fail "the limits: $s"
[ "$(ask '{"do":"recipe","recipe":1,"field":"coarseness","value":85}' | field ok)" = True ] && [ "$(recipe_of 1 coarseness_um)" = 85 ] \
	&& [ "$(ask '{"do":"recipe","recipe":1,"field":"coarseness","value":150}' | field ok)" = True ] && [ "$(recipe_of 1 coarseness_um)" = 150 ] \
	&& pass "a recipe's distance of 85 µm, then 150 µm, is saved and reads back as such" || fail "85 and 150 µm: $(ask '{"get":"recipes"}')"
[ "$(ask '{"do":"recipe","recipe":1,"field":"coarseness","value":392}' | field ok)" = False ] && [ "$(ask '{"do":"recipe","recipe":1,"field":"coarseness","value":4}' | field ok)" = False ] \
	&& [ "$(recipe_of 1 coarseness_um)" = 150 ] && pass "past the stock's 391 µm, or below its 5, is refused" || fail "392 or 4 µm went: $(recipe_of 1 coarseness_um)"
[ "$(ask '{"do":"distance","um":400}' | field ok)" = False ] && [ "$(ask '{"do":"distance","um":4}' | field ok)" = False ] && [ "$(signed)" = 0 ] \
	&& pass "a drive past the stock's limits is refused, the discs not moved" || fail "400 or 4 µm went, at $(signed)"
ask '{"do":"distance","um":85}' > /tmp/answer.txt && pass "a drive to 85 µm, 16.2 µm past the stored 68.8, goes" || fail "85 µm refused: $(cat /tmp/answer.txt)"
# The stock's approach from below: up to the swing position, 85 + 30 µm, then down to 85 µm (729 counts).
top=0
for n in $(seq 1 200); do
	c=$(signed); [ "$c" -gt "$top" ] && top=$c
	[ "$(ask '{"get":"state"}' | field moving)" = False ] && break
	sleep 0.05
done
s=$(ask '{"get":"state"}'); c=$(echo "$s" | field counts)
[ "$(echo "$s" | field move)" = there ] && within "$c" 726 732 && pass "the discs went to 85 µm, $c counts" || fail "85 µm: $s"
[ "$top" -ge 1900 ] && pass "by way of the stock's 30 µm swing-back: up to $top counts, 729 + 1350 its swing position" || fail "no 30 µm swing-back: at most $top counts"
[ "$(ask '{"do":"setting","key":"Grinding.Agsa.LimitLower1um","value":5}' | field ok)" = True ] || fail "the lower limit of 5 µm was refused"
python3 -I -c '
import sqlite3, sys
db = sqlite3.connect(sys.argv[1]); db.execute("INSERT OR REPLACE INTO settings VALUES (\"Grinding.Agsa.LimitLower1um\", \"20\")"); db.commit()
' $tree/var/lib/coffee/coffee.db
[ "$(ask '{"get":"state"}' | field dd_limits_um)" = "[20, 391]" ] && [ "$(ask '{"do":"recipe","recipe":1,"field":"coarseness","value":19}' | field ok)" = False ] \
	&& [ "$(ask '{"do":"recipe","recipe":1,"field":"coarseness","value":20}' | field ok)" = True ] \
	&& pass "Grinding.Agsa.LimitLower1um 20 is agsaLimitLower: 19 µm refused, 20 taken" || fail "the lower limit: $(ask '{"get":"state"}' | field dd_limits_um)"
kill -TERM $program; wait $program || true
c=$(signed)
within "$c" -3 3 && pass "at its end the discs are back at 0 from 85 µm: $c" || fail "not back at 0: $c"
unsims

echo "-- the radio module and the nozzle light, the load cell's calibration, the records"
board; echo 0 > $tree/grams; feed; sims; sleep 0.3
python3 -I - $tree/run/stock-db <<'PY'
import json, sqlite3, sys
d = sys.argv[1]
c = json.load(open(d + "/HsgConfig.json"))
c.update({"calibrationWaitTaraTimeoutSec": 8, "calibrationWaitReferenceTimeoutSec": 4, "loadCellCalibrationAverageDurationSec": 2,
          "loadCellCalibrationMinStableWeightRatio": 20})
json.dump(c, open(d + "/HsgConfig.json", "w"))
db = sqlite3.connect(d + "/HsgSqlite.db")
db.executemany("INSERT INTO settings VALUES (?,?)", [("System.PermanentLedLightingEnabled", "true"), ("System.PermanentLedColorRgb", "#d9d9d9"),
    ("Gbw.LastGbwCalibrationDate", "2025-09-10"), ("Gbw.CalibrationReminderInterval", "2"), ("Gbw.Sensitivity", "Medium")])
# The grind log: one more successful row today, one unsuccessful, one of 2020; the tree's own is of 2026-12-01.
import datetime
now = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
db.executemany("INSERT INTO grind_log VALUES (?,?,?,?,?,0,688,?,300,?,?,1,0,NULL)", [(2, "g-2", now, 1, 1, 4300, 18200, 1),
    (3, "g-3", now, 2, 2, 6500, 0, 0), (4, "g-4", "2020-01-01T08:00:00Z", 2, 2, 6400, 0, 1)])
db.commit()
PY
$build/coffee-control --root $tree --socket /run/control.sock --seconds 110 > /tmp/control.txt & program=$!
sleep 2.5
radio() { ask '{"get":"state"}' | grind_field radio "$1"; }
[ "$(radio alive)" = True ] && [ "$(radio version_no)" = 01.11 ] && [ "$(radio esp_state)" = Ok ] && [ "$(alert EspAliveFailed uuid)" = None ] \
	&& pass "the module on uart5's line, found by name: alive by its pongs, its version 01.11, no alert" || fail "the radio: $(ask '{"get":"state"}' | field radio)"
grep -q '"color":14277081,"function":2' $tree/radio.log && pass "alive, the permanent light, #d9d9d9, faded in" || fail "the idle light: $(cat $tree/radio.log)"
ask '{"do":"grind","seconds":0.5}' > /dev/null
sleep 0.5
grep -q '"color":16777215,"function":2' $tree/radio.log && pass "grinding: white" || fail "the grind's light: $(cat $tree/radio.log)"
: > $tree/radio.log
sleep 2.5
[ ! -s $tree/radio.log ] && pass "the grind over, white stays for 3 s" || fail "too soon: $(cat $tree/radio.log)"
sleep 1.5
grep -q '"color":14277081,"function":2' $tree/radio.log && pass "then the idle colour again" || fail "after the grind: $(cat $tree/radio.log)"
ask '{"do":"light","action":"adjust_start"}' > /dev/null; ask '{"do":"light","action":"adjust_color","color":"#0000ff"}' > /dev/null
sleep 0.2
[ "$(tail -n 1 $tree/radio.log | grep -c '"color":255,"function":1')" = 1 ] && pass "the colour picker: its colour at once" || fail "adjust: $(cat $tree/radio.log)"
ask '{"do":"light","action":"adjust_stop"}' > /dev/null
[ "$(ask '{"do":"setting","key":"System.PermanentLedColorRgb","value":"#00ff00"}' | field ok)" = True ] && sleep 0.2 \
	&& [ "$(tail -n 1 $tree/radio.log | grep -c '"color":16711680,"function":1')" = 1 ] && pass "a new permanent colour, #00ff00 as 0xff0000, set at once" || fail "the colour: $(tail -n 2 $tree/radio.log)"
[ "$(ask '{"do":"setting","key":"System.PermanentLedColorRgb","value":"green"}' | field ok)" = False ] && pass "a colour not #rrggbb is refused" || fail "green went"
[ "$(ask '{"do":"light","action":"blink"}' | field ok)" = False ] && pass "an unknown light action is refused" || fail "blink went"

ask '{"do":"screen","grind_start":true}' > /dev/null
[ "$(alert LoadCellCalibrationReminder uuid)" != None ] && pass "calibrated 2025-09-10, weekly: the reminder raised on the main screen" || fail "the reminder: $(ask '{"get":"state"}' | field alerts)"
ask '{"do":"grind","seconds":2}' > /dev/null
[ "$(ask '{"do":"loadcell_calibration","action":"start"}' | field ok)" = False ] && pass "the load cell's calibration is refused while grinding" || fail "it started while grinding"
wait_idle || true
cal() { ask '{"get":"state"}' | grind_field loadcell_calibration "$1"; }
until_cal() { for w in $(seq 1 60); do [ "$(cal state)" = "$1" ] && return 0; sleep 0.25; done; return 1; }
[ "$(ask '{"do":"loadcell_calibration","action":"start"}' | field reference_mg)" = 1000000 ] && pass "started, its reference 1000 g" || fail "the start"
until_cal WaitInsertWeight && pass "the empty scale still: its tara, $(cal tara_counts) counts" || fail "no tara: $(ask '{"get":"state"}' | field loadcell_calibration)"
echo 1000 > $tree/grams
until_cal Done && pass "1000 g put on and settled: done" || fail "not done: $(ask '{"get":"state"}' | field loadcell_calibration)"
c1=$(ask_db "SELECT value FROM machine_config WHERE key = 'gbwAdcToWeightC1'" | tr -d "(),'")
c0=$(ask_db "SELECT value FROM machine_config WHERE key = 'gbwAdcToWeightC0'" | tr -d "(),'")
within "$c1" -0.0782 -0.0774 && within "$c0" 2305 2328 && pass "stored: C1 $c1, C0 $c0, the made-up scale's -0.0778 and 2316" || fail "C0 $c0, C1 $c1"
ask '{"do":"loadcell_calibration","action":"stop"}' > /dev/null
sleep 1
within "$(ask '{"get":"state"}' | field weight_g)" 990 1010 && pass "the screen left: the new pair weighs the 1000 g" || fail "the weight: $(ask '{"get":"state"}' | field weight_g)"
[ "$(ask_db "SELECT value FROM settings WHERE key = 'Gbw.LastGbwCalibrationDate'")" = "('$(date +%Y-%m-%d)',)" ] && [ "$(alert LoadCellCalibrationReminder uuid)" = None ] \
	&& pass "the date kept, the reminder revoked" || fail "the date: $(ask_db "SELECT value FROM settings WHERE key = 'Gbw.LastGbwCalibrationDate'")"
ask '{"get":"service_log"}' | grep -q '"details":"{\\"@type\\":\\"LoadcellCalibration\\",\\"customWeightMg\\":0,\\"customWeightUsed\\":0}"' \
	&& pass "the service log: LoadcellCalibration, as the stock's rows read" || fail "the event: $(ask '{"get":"service_log"}')"
ask '{"do":"setting","key":"Gbw.CalibrationCustomWeightEnable","value":true}' > /dev/null
[ "$(ask '{"do":"setting","key":"Gbw.CalibrationCustomWeight","value":1100000}' | field ok)" = False ] && pass "a custom weight of 1100 g is refused" || fail "1100 g went"
ask '{"do":"setting","key":"Gbw.CalibrationCustomWeight","value":500000}' > /dev/null
[ "$(ask '{"do":"loadcell_calibration","action":"start"}' | field reference_mg)" = 500000 ] && pass "the custom weight on: its 500 g the reference" || fail "the custom weight"
until_cal Failed
[ "$(cal failed)" = CalibrationWaitInsertWeightTimeout ] && pass "nothing more put on: CalibrationWaitInsertWeightTimeout after the 4 s set" || fail "the failure: $(ask '{"get":"state"}' | field loadcell_calibration)"
ask '{"do":"loadcell_calibration","action":"stop"}' > /dev/null
echo 0 > $tree/grams
[ "$(ask '{"do":"setting","key":"Gbw.Sensitivity","value":"High"}' | field ok)" = True ] \
	&& ask '{"get":"service_log"}' | grep -q 'LoadcellGbwResolutionChange\\",\\"from\\":\\"Medium\\",\\"to\\":\\"High' \
	&& pass "the sensitivity Medium to High, logged" || fail "the sensitivity: $(ask '{"get":"service_log"}')"

c=$(ask '{"get":"counters"}')
[ "$(echo "$c" | grind_field counters powerOnCycles)" = 41 ] && [ "$(echo "$c" | field disc_health)" = 0.01 ] \
	&& pass "the counters: one more power-on cycle, the discs' health at least 1 %" || fail "the counters: $c"
[ "$(ask '{"do":"disc_usage_reset"}' | field ok)" = True ] && [ "$(ask '{"get":"counters"}' | grind_field counters discUsageTime100ms)" = 0 ] \
	&& ask '{"get":"service_log"}' | grep -q 'DiscUsageReset\\",\\"oldDiscUsage100ms\\":8' && pass "the discs' usage reset, logged with the old" || fail "the reset: $(ask '{"get":"service_log"}')"
[ "$(ask '{"do":"disc_usage_reset"}' | field ok)" = False ] && pass "at 0 it is refused" || fail "reset twice"
st() { ask "{\"get\":\"statistics\",\"timeframe\":$1}" | python3 -I -c 'import json, sys; s = json.loads(sys.stdin.readline()); print(s["today"]["count"], s["total"]["count"], s["total"]["weight_mg"], len(s["recipes"]), s["reset"])'; }
[ "$(st 0)" = "1 3 36250 2 None" ] && pass "the statistics: 1 today, 3 in all, the unsuccessful left out, 2 recipes" || fail "statistics: $(st 0)"
[ "$(ask '{"get":"statistics","timeframe":3}' | python3 -I -c 'import json, sys; r = json.loads(sys.stdin.readline())["recipes"]; print(sum(x["count"] for x in r))')" -le 2 ] \
	&& pass "this month leaves 2020 out" || fail "this month: $(ask '{"get":"statistics","timeframe":3}')"
[ "$(ask '{"get":"statistics","timeframe":4}' | field ok)" = False ] && pass "a timeframe not 0 to 3 is refused" || fail "timeframe 4 went"
ask '{"do":"statistics_reset"}' > /dev/null
set -- $(st 0)
[ "$1 $2 $4" = "0 0 0" ] && [ "$5" != None ] && pass "reset: nothing before it counts, nothing deleted" || fail "after the reset: $*"
[ "$(ask '{"get":"shot_log"}' | python3 -I -c 'import json, sys; print(len(json.loads(sys.stdin.readline())["grinds"]))')" = 4 ] && pass "the shot log keeps every row" || fail "the shot log"

touch $tree/radio.silent
sleep 6
[ "$(radio alive)" = False ] && [ "$(alert EspAliveFailed uuid)" != None ] && pass "the module silent for 5 s: not alive, EspAliveFailed" || fail "silent: $(ask '{"get":"state"}' | field radio)"
echo C1.00 > $tree/radio.version
rm $tree/radio.silent
sleep 1
[ "$(radio alive)" = True ] && [ "$(alert EspAliveFailed uuid)" = None ] && pass "answering again: alive, the alert revoked" || fail "again: $(ask '{"get":"state"}' | field radio)"
sleep 1
[ "$(radio version_no)" = C1.00 ] && [ "$(radio firmware_update_required)" = False ] && pass "our module firmware's C1.00: no update wanted" || fail "C1.00: $(ask '{"get":"state"}' | field radio)"
touch $tree/radio.silent; echo 01.10 > $tree/radio.version
sleep 6
rm $tree/radio.silent
sleep 2
[ "$(radio version_no)" = 01.10 ] && [ "$(radio firmware_update_required)" = True ] && pass "another stock version, 01.10: an update wanted" || fail "01.10: $(ask '{"get":"state"}' | field radio)"
rm $tree/radio.version
kill -TERM $program; wait $program || true
unsims

echo "-- the disc calibration and the lower limit, on a made-up board"
# Stored 2 µm, but the discs touch 3 µm below where they are: the true distance is 3 µm, the calibration's to find.
floor=-135; board; sed -i 's/"ddValue":688/"ddValue":20/' $tree/run/stock-db/lockedDdStore.json
python3 -I -c '
import sqlite3, sys
db = sqlite3.connect(sys.argv[1]); db.execute("INSERT INTO alert_log VALUES (6,8,\"{disc}\",\"2026-11-03T08:00:00Z\",\"\",1,NULL)"); db.commit()
' $tree/run/stock-db/HsgSqlite.db
feed; sims; sleep 0.3
$build/coffee-control --root $tree --socket /run/control.sock --seconds 60 > /tmp/control.txt & program=$!
sleep 1.5
until_still || true
dc() { ask '{"get":"state"}' | grind_field disc_calibration "$1"; }
within "$(signed)" 130 140 && pass "2 µm is under the lower limit of 5: driven to it at the start, $(signed) counts" || fail "the start: $(signed), $(ask '{"get":"state"}' | field move)"
[ "$(ask '{"do":"disc_calibration","action":"step","close":true}' | field ok)" = False ] && pass "a step with the grind motor off is refused" || fail "a step without the motor"
[ "$(ask '{"do":"disc_calibration","action":"start"}' | field ok)" = False ] && [ "$(dc motor)" = False ] && pass "the top button not held: the motor does not start" || fail "started with the button up"
printf 1 > $tree/dev/input/event1
ask '{"do":"disc_calibration","action":"start"}' > /dev/null
sleep 0.3
printf 0 > $tree/dev/input/event1
sleep 0.2
[ "$(dc motor)" = False ] && tail -n 1 $tree/motor.log | grep -q '^off' && pass "the top button let go, read from the button: the motor stops, with no stop asked" || fail "ran on after the button: $(ask '{"get":"state"}' | field disc_calibration)"
printf 1 > $tree/dev/input/event1
ask '{"do":"disc_calibration","action":"start"}' > /dev/null
sleep 0.3
[ "$(dc motor)" = True ] && tail -n 1 $tree/motor.log | grep -q '^on' && pass "the top button held: the grind motor runs" || fail "the motor: $(ask '{"get":"state"}' | field disc_calibration)"
last=99999
for k in $(seq 1 30); do
	ask '{"do":"disc_calibration","action":"step","close":true}' > /dev/null || true
	until_still || true
	c=$(signed); [ "$c" = "$last" ] && break; last=$c
done
[ "$(signed)" -le -130 ] && pass "closed 25 ms a knob step until the discs touch, at $(signed) counts, $(dc rotate_counter) steps" || fail "the steps: $(signed)"
ask '{"do":"disc_calibration","action":"stop"}' > /dev/null
printf 0 > $tree/dev/input/event1
sleep 0.3
tail -n 1 $tree/motor.log | grep -q '^off' && pass "let go: the grind motor off" || fail "the motor: $(tail -n 2 $tree/motor.log)"
ask '{"do":"disc_calibration","action":"back"}' > /dev/null
[ "$(dc ask_store)" = True ] && pass "back: asked whether to store" || fail "back: $(ask '{"get":"state"}' | field disc_calibration)"
[ "$(ask '{"do":"disc_calibration","action":"store"}' | field ok)" = True ] && [ "$(dc message)" = "Disc distance calibration done!" ] \
	&& within "$(ask '{"get":"state"}' | field distance_um)" -0.1 0.1 && pass "stored: here is 0 µm" || fail "store: $(ask '{"get":"state"}')"
[ "$(python3 -I -c 'import json, sys; print(json.load(open(sys.argv[1]))["ddValue"])' $tree/var/lib/coffee/dd-store.json)" -ge 29 ] && pass "our store: $(cat $tree/var/lib/coffee/dd-store.json), the start 3 µm from 0" || fail "our store: $(cat $tree/var/lib/coffee/dd-store.json)"
[ "$(alert DiscCalibrationMissing uuid)" = None ] && ask '{"get":"service_log"}' | grep -q '"name":"AgsaCalibration"' && pass "DiscCalibrationMissing revoked, AgsaCalibration logged" || fail "after the store: $(ask '{"get":"service_log"}')"
# The zero moved: whether every recipe moves with it is asked [my decision, 2026-12-04]; Yes moves each by the shift.
shift=$(dc shift_um)
[ "$(dc ask_shift)" = True ] && [ "$shift" != 0 ] && pass "the zero moved $shift µm: whether the recipes move with it is asked" || fail "no question: $(ask '{"get":"state"}' | field disc_calibration)"
coarse() { ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; print(" ".join(str(round(r["coarseness_um"])) for r in json.load(sys.stdin)["recipes"]))'; }
before=$(coarse)
moved=$(ask '{"do":"disc_calibration","action":"shift_recipes"}' | field recipes_moved)
after=$(coarse)
want=$(python3 -I -c 'import sys; s = int(sys.argv[1]); print(" ".join(str(min(391, max(5, int(c) - s))) for c in sys.argv[2:]))' "$shift" $before)
[ "$after" = "$want" ] && [ "$moved" -gt 0 ] && pass "Yes: every recipe less $shift µm, $before to $after" || fail "the recipes: $before to $after, not $want ($moved)"
[ "$(ask '{"do":"disc_calibration","action":"shift_recipes"}' | field ok)" = False ] && [ "$(coarse)" = "$after" ] && pass "asked once only: a second answer is refused, nothing moved twice" || fail "moved twice: $(coarse)"
[ "$(ask '{"do":"setting","key":"Grinding.Agsa.LimitLower1um","value":4}' | field ok)" = False ] && pass "a lower limit under 5 µm is refused" || fail "4 µm went"
[ "$(ask '{"do":"setting","key":"Grinding.Agsa.LimitLower1um","value":10}' | field ok)" = True ] && ask '{"get":"service_log"}' | grep -q 'AgsaLowerLimitSet\\",\\"fromAsIntUm\\":5,\\"toAsIntUm\\":10' \
	&& pass "the lower limit 10 µm, logged from 5" || fail "the limit: $(ask '{"get":"service_log"}')"
ask '{"do":"screen","grind_start":true}' > /dev/null
sleep 0.3; until_still || true
within "$(ask '{"get":"state"}' | field distance_um)" 9.8 10.4 && pass "the menu left: the discs driven up to the limit, $(ask '{"get":"state"}' | field distance_um) µm" || fail "ensure: $(ask '{"get":"state"}')"
# A recipe selected: once the calibration is stored or discarded, the discs go to its distance at once [my decision, 2026-12-04].
ask '{"do":"select","recipe":1}' > /dev/null
want=$(ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; print([r["coarseness_um"] for r in json.load(sys.stdin)["recipes"] if r["recipe_index"] == 1][0])')
printf 1 > $tree/dev/input/event1
ask '{"do":"disc_calibration","action":"start"}' > /dev/null
sleep 0.3
ask '{"do":"disc_calibration","action":"step","close":false}' > /dev/null || true
until_still || true
printf 0 > $tree/dev/input/event1
sleep 0.2
ask '{"do":"disc_calibration","action":"back"}' > /dev/null
ask '{"do":"disc_calibration","action":"discard"}' > /dev/null
sleep 0.3
for k in $(seq 1 100); do [ "$(ask '{"get":"state"}' | field moving)" = False ] && break; sleep 0.2; done
within "$(ask '{"get":"state"}' | field distance_um)" $(python3 -I -c "print($want - 0.5, $want + 0.5)") && pass "left with recipe 1 selected: the discs driven to its $want µm (the store drives the same way)" || fail "after the calibration: $(ask '{"get":"state"}' | field distance_um), not $want: $(ask '{"get":"state"}' | field move)"
echo "-- the load cell disabled"
byweight=$(ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; print(sum(r["mode"] == "ByWeight" for r in json.load(sys.stdin)["recipes"]))')
ask '{"do":"portafilter_mask","recipe":1,"mask":1}' > /dev/null || true
a=$(ask '{"do":"load_cell","disabled":true}')
[ "$(echo "$a" | field ok)" = True ] && [ "$(echo "$a" | field converted)" = "$byweight" ] && [ "$byweight" -gt 0 ] \
	&& [ "$(ask '{"get":"recipes"}' | python3 -I -c 'import json, sys; print(sum(r["mode"] == "ByWeight" for r in json.load(sys.stdin)["recipes"]))')" = 0 ] \
	&& pass "disabled: its $byweight recipes by weight made by time" || fail "load_cell: $a $(ask '{"get":"recipes"}')"
[ "$(ask '{"get":"settings"}' | grind_field settings Grinding.LoadCell.Disabled)" = true ] && [ "$(pfs recipe_index | grep -c '[0-9]\]')" = 0 ] \
	&& pass "the setting set, no portafilter keeps a recipe" || fail "after: $(pfs recipe_index)"
ask '{"get":"service_log"}' | grep -q 'LoadcellEnable' && pass "LoadcellEnable logged" || fail "the log: $(ask '{"get":"service_log"}')"
[ "$(ask '{"do":"recipe","recipe":1,"field":"mode","value":"ByWeight"}' | field ok)" = False ] && pass "a recipe by weight is refused while it is disabled" || fail "by weight went"
[ "$(ask '{"do":"load_cell","disabled":false}' | field converted)" = 0 ] && [ "$(ask '{"get":"settings"}' | grind_field settings Grinding.LoadCell.Disabled)" = false ] \
	&& pass "enabled again" || fail "enable: $(ask '{"get":"settings"}')"
kill -TERM $program; wait $program || true
$build/coffee-control --root $tree --socket /run/control.sock --seconds 5 > /tmp/control.txt & program=$!
sleep 1.5
within "$(ask '{"get":"state"}' | field stored_um)" 2.9 3.1 && pass "the next start reads our store: 3 µm where the counter starts" || fail "restart: $(ask '{"get":"state"}' | field stored_um)"
wait $program || true
unsims; floor=

echo "-- ours keeps the discs' distance (--keeps-distance, once it has replaced the stock system)"
board; feed; sims; sleep 0.3
store=$tree/var/lib/coffee/dd-store.json
counter=$tree/sys/devices/platform/soc/5c007000.bus/44001000.timer/44001000.timer:counter/counter2/count0/count
ddv() { python3 -I -c 'import json, sys; d = json.load(open(sys.argv[1])); print(d["ddValue"], str(d["locked"]).lower())' $store; }
st() { ask '{"get":"state"}' | field "$1"; }
still() { for w in $(seq 1 80); do [ "$(st moving)" = False ] && return 0; sleep 0.25; done; return 1; }
keeps() { $build/coffee-control --root $tree --socket /run/control.sock --keeps-distance --seconds 60 > /tmp/control.txt & program=$!; sleep 1.5; }
stop() { kill -TERM $program; wait $program || true; }
keeps
[ "$(st keeps_distance)" = True ] && [ "$(st distance_known)" = True ] && [ ! -e $store ] \
	&& pass "it says it keeps the distance, known, and has no store before a drive: the stock's 68.8 µm" || fail "start: $(ask '{"get":"state"}' | head -c 300)"
ask '{"do":"distance","um":70.8}' | grep -q '"ok":true' && still && pass "a drive to 70.8 µm" || fail "drive: $(st move)"
set -- $(ddv); [ "$2" = false ] && [ "$1" -ge 704 ] && [ "$1" -le 712 ] && pass "its end saved, unlocked: $1" || fail "the store after a drive: $(cat $store)"
stop
c=$(signed); [ "$c" -ge 60 ] && pass "its end leaves the discs where they are: counter $c, not back at 0" || fail "the end drove back: counter $c"
set -- $(ddv); [ "$2" = false ] && [ "$1" -ge 704 ] && pass "and the store says where: $1" || fail "the store at the end: $(cat $store)"
keeps
within "$(st distance_um)" 70.4 71.2 && pass "started again within a boot, the counter at $c: $(st distance_um) µm" || fail "restart: $(st distance_um)"
stop
# A reboot: the counter back at 0, the discs where they were.
unsims; printf '0\n' > $counter; feed; sims; sleep 0.3
keeps
within "$(st distance_um)" 70.4 71.2 && pass "after a reboot the store is the distance: $(st distance_um) µm" || fail "reboot: $(st distance_um)"
ask '{"do":"distance","um":65.0}' > /tmp/answer.txt; set -- $(ddv)
[ "$2" = true ] && [ "$(st moving)" = True ] && pass "locked while the discs move: $1, where they set off" || fail "not locked during the drive: $(cat $store)"
grep -q '"ok":true' /tmp/answer.txt && still && within "$(st distance_um)" 64.8 65.4 && pass "65 µm, 5.8 below the store, is driven: $(st distance_um)" || fail "65 µm: $(st move) $(st distance_um)"
stop
set -- $(ddv); [ "$1" -ge 646 ] && [ "$1" -le 654 ] && pass "saved at 65 µm: $1" || fail "the store at 65 µm: $(cat $store)"
# A drive cut short: the store left locked.
printf '{\n    "ddValue": 650,\n    "locked": true\n}\n' > $store
keeps
[ "$(st distance_known)" = False ] && ask '{"get":"state"}' | grep -q DiscCalibrationMissing && pass "a locked store: it starts, the distance not known, DiscCalibrationMissing" || fail "locked: $(head -c 300 /tmp/control.txt)"
ask '{"do":"distance","um":66}' | grep -q '"ok":true' && still && pass "a drive goes with the distance not known, as the stock's" || fail "a drive with the distance not known: $(st move)"
stop
set -- $(ddv); [ "$2" = false ] && pass "its end unlocks the store" || fail "still locked after a drive: $(cat $store)"
printf '{\n    "ddValue": 650,\n    "locked": true\n}\n' > $store
# Without --keeps-distance, a store of ours locked stops the start, as before the replacement.
control --seconds 5 > /tmp/control.txt && fail "a locked store of ours went unseen without --keeps-distance" || { grep -q "dd-store.json: locked" /tmp/control.txt && pass "without --keeps-distance a locked store of ours is refused" || fail "locked, ours: $(cat /tmp/control.txt)"; }
unsims

echo "-- cases that must fail"
board; feed; sims; sleep 0.3
printf '{"ddValue":688,"locked":true}\n' > $tree/run/stock-db/lockedDdStore.json
control --seconds 5 > /tmp/control.txt && fail "a locked store went unseen" || { grep -q "locked" /tmp/control.txt && pass "a locked store is refused" || fail "locked: $(cat /tmp/control.txt)"; }
printf '{"ddValue":688,"locked":false}\n' > $tree/run/stock-db/lockedDdStore.json
rm $tree/dev/watchdog
control --seconds 5 > /tmp/control.txt && fail "no watchdog went unseen" || { grep -q "/dev/watchdog" /tmp/control.txt && pass "no watchdog is refused" || fail "no watchdog: $(cat /tmp/control.txt)"; }
: > $tree/dev/watchdog
$build/coffee-control --root $tree --socket /run/control.sock --seconds 30 > /tmp/control.txt & program=$!
sleep 1
ask '{"do":"grind","seconds":20}' > /dev/null || true
sleep 0.3
kill $feed; wait $feed 2>/dev/null || true
wait $program && fail "a scale that stopped went unseen" || { grep -q "the scale stopped" /tmp/control.txt && pass "a scale that stops ends it" || fail "the scale stopped: $(cat /tmp/control.txt)"; }
tail -n 1 $tree/motor.log | grep -q '^off' && pass "and the grind motor is off" || fail "the motor was left on: $(cat $tree/motor.log)"
unsims
board old; feed; sims; sleep 0.3
control --seconds 5 > /tmp/control.txt && fail "a stock database without a column went unseen" || { grep -q "the stock's data: .*recipe_brew_weight" /tmp/control.txt && pass "a stock database it cannot take whole is refused: $(grep -o 'no such column.*' /tmp/control.txt)" || fail "old schema: $(cat /tmp/control.txt)"; }
python3 -I -c '
import sqlite3, sys
db = sqlite3.connect(sys.argv[1])
assert db.execute("SELECT count(*) FROM recipe_data").fetchone()[0] == 0
assert db.execute("SELECT count(*) FROM settings WHERE key = \"Coffee.ImportedFromStock\"").fetchone()[0] == 0
' $tree/var/lib/coffee/coffee.db && pass "and nothing of it was taken" || fail "part of it was taken"
unsims
exit $ok
