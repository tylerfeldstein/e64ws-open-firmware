#!/bin/sh
# The screen program's checks, run by ../test.sh inside its container with the build folder as $1: test.cpp, the
# clicks' state machine and the screens drawn into memory from made-up states; the pictures it draws are left in
# /tmp/screen, and copied to $2 when it is given.
set -eu
mkdir -p /tmp/screen
$1/coffee-screen-test "$(dirname "$0")/art" /tmp/screen
if [ -n "${2:-}" ]; then cp /tmp/screen/*.ppm "$2"/; fi
