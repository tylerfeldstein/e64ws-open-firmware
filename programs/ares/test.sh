#!/bin/sh
# coffee-ares's checks, run by ../test.sh inside its container with the build folder as $1: its attributes, frames
# and timing with no radio (test.cpp), then the program itself: a dry run that touches nothing, and the names and
# arguments it must refuse.
set -u
build=$1
ok=0
"$build/coffee-ares-test" || ok=1
try() {  # try <expected exit> <what> [arguments]
	want=$1; what=$2; shift 2
	"$build/coffee-ares" "$@" > /tmp/ares.out 2>&1; got=$?
	if [ "$got" = "$want" ]; then echo "ok    $what (exit $got)"; else echo "FAIL  $what: exit $got, not $want"; cat /tmp/ares.out; ok=1; fi
}
try 0 "a dry run" --name WDGm_E64WS0001 --dry-run
grep -q "advertisement 02 01 06 0F 09 57 44 47 6D 5F 45 36 34 57 53 30 30 30 31 03 03 E0 FF" /tmp/ares.out \
	&& echo "ok    the advertisement: flags, the complete local name, the service FFE0" || { echo "FAIL  the advertisement"; cat /tmp/ares.out; ok=1; }
try 2 "the other vendor's WDGm_M name is refused" --name WDGm_M12345 --dry-run
try 2 "a name not WDGm_ is refused" --name ARES_12345 --dry-run
try 2 "a name too long for the advertisement is refused" --name WDGm_12345678901234567890 --dry-run
try 2 "an unknown argument is refused" --loud
try 2 "negative seconds are refused" --seconds -1 --dry-run
exit $ok
