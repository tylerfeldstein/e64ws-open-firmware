#!/bin/sh
# coffee-module's checks, with no module: what it refuses, and what --dry-run says. The protocol itself is tried
# against a bench ESP32 (bench.sh), since only a chip answers it.
#   sh module/test.sh <build directory>
set -u
m=$1/coffee-module
ok=0
expect() { # $1 the exit wanted, then the arguments
	want=$1; shift
	"$m" "$@" > /tmp/module-test.out 2>&1; got=$?
	if [ "$got" = "$want" ]; then echo "ok    exit $got: $*"; else echo "FAIL  exit $got, not $want: $*"; cat /tmp/module-test.out; ok=1; fi
}
expect 2
expect 2 erase
expect 2 backup
expect 2 write /dev/null
expect 2 write /dev/null 0x1001
expect 2 write /dev/null 0x1000000
expect 2 --baud 9600 identify
expect 2 --unknown identify
expect 1 --dry-run write /nonexistent 0x10000
printf 'x' > /tmp/module-test.bin
expect 0 --bench /dev/null --dry-run write /tmp/module-test.bin 0x10000
grep -q "would write 1 bytes" /tmp/module-test.out || { echo "FAIL  the dry run does not say the write"; ok=1; }
expect 0 --bench /dev/null --dry-run backup /tmp/module-test-backup.bin
[ ! -e /tmp/module-test-backup.bin ] || { echo "FAIL  a dry run wrote a file"; ok=1; }
expect 1 --bench /dev/null identify

# coffee-radio-trial on a made-up tree: ROOT runs nothing on a module.
t=/tmp/trial-tree; rm -rf $t; mkdir -p $t/data/coffee/module $t/sys/class/net $t/sys/class/bluetooth
trial() { ROOT=$t sh "$(dirname "$0")/radio-trial.sh" "$@" > /tmp/trial.out 2>&1; }
state() { sed -n "s/^$1=//p" $t/data/coffee/module/trial; }
check() { if eval "$1"; then echo "ok    $2"; else echo "FAIL  $2"; cat /tmp/trial.out; ok=1; fi; }
head -c 8388608 /dev/zero > $t/data/coffee/module/flash.bin
good=$(md5sum $t/data/coffee/module/flash.bin | cut -d' ' -f1)
printf '\351rest of an app' > /tmp/trial-app.bin
check '! trial start /tmp/trial-app.bin 0123 && [ ! -e $t/data/coffee/module/trial ]' "a backup not the one named: no trial"
check '! trial start /dev/null $good' "an empty file: no trial"
check 'trial && false || [ $? = 2 ]' "no verb: usage"
check 'trial start /tmp/trial-app.bin $good && [ "$(state boots)" = 0 ] && [ -s $t/data/coffee/module/trial.bin ]' "started: the app kept, no boots yet"
check '! trial start /tmp/trial-app.bin $good' "a second start while one is on: refused"
trial before; trial before; trial before
check '[ "$(state boots)" = 3 ] && [ -e $t/data/coffee/module/trial ]' "three boots unproven: still on"
trial before
check '[ ! -e $t/data/coffee/module/trial ] && [ -e $t/data/coffee/module/trial.failed ] && grep -q "would write" /tmp/trial.out' "the fourth: the backup put back, before the driver"
rm $t/data/coffee/module/trial.failed
trial start /tmp/trial-app.bin $good; trial before; mkdir $t/sys/class/net/ethsta0; trial after
check '[ -e $t/data/coffee/module/trial.failed ] && grep -q "no hci0" /tmp/trial.out' "Wi-Fi without Bluetooth: not ours, the backup put back"
rm $t/data/coffee/module/trial.failed
trial start /tmp/trial-app.bin $good; mkdir $t/sys/class/bluetooth/hci0
trial before; trial after; trial before; trial after
check '[ "$(state proven)" = 2 ] && [ "$(state boots)" = 0 ]' "proven twice: ethsta0 and hci0"
trial before; trial after
check '[ ! -e $t/data/coffee/module/trial ] && [ -e $t/data/coffee/module/trial.passed ]' "proven three times: passed, the trial over"
check 'trial before && trial after && [ ! -e $t/data/coffee/module/trial.failed ]' "no trial on: before and after do nothing"
rm $t/data/coffee/module/trial.passed
trial start /tmp/trial-app.bin $good; echo changed >> $t/data/coffee/module/flash.bin; rmdir $t/sys/class/bluetooth/hci0
check '! trial after && grep -q "nothing written" /tmp/trial.out' "a backup changed since the start: not written"
exit $ok
