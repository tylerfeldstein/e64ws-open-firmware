#!/bin/sh
# coffee-app's checks, run by ../test.sh inside its container with the build folder as $1: test.py, on a made-up board
# beside a made-up control program, on a port of its own. Every check works on made-up files and touches nothing.
set -eu
build=$1
here=$(cd "$(dirname "$0")" && pwd)
root=/tmp/app
rm -rf $root; mkdir -p $root
timeout 110 python3 -I $here/test.py "$build" $root
