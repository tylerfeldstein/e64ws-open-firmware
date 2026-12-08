#!/bin/sh
# coffee-bookoo's checks, run by ../test.sh inside its container with the build folder as $1: its frames, the
# advertisements, its attribute client and its shots with no radio (test.cpp), then the program itself: dry runs that
# touch nothing, and the arguments it must refuse.
set -u
build=$1
ok=0
"$build/coffee-bookoo-test" || ok=1
try() {  # try <expected exit> <what> [arguments]
	want=$1; what=$2; shift 2
	"$build/coffee-bookoo" "$@" > /tmp/bookoo.out 2>&1; got=$?
	if [ "$got" = "$want" ]; then echo "ok    $what (exit $got)"; else echo "FAIL  $what: exit $got, not $want"; cat /tmp/bookoo.out; ok=1; fi
}
try 0 "a dry run" --dry-run
grep -q "subscribe to FF11 of service 0FFE" /tmp/bookoo.out && echo "ok    it says what it would do" || { echo "FAIL  the dry run's words"; cat /tmp/bookoo.out; ok=1; }
try 0 "a dry run of a search by hand" --scan 10 --dry-run
try 2 "a search of more than 60 s is refused" --scan 61 --dry-run
try 2 "negative seconds are refused" --seconds -1 --dry-run
try 2 "an unknown argument is refused" --loud
exit $ok
