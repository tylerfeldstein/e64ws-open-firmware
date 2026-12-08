#!/bin/sh
# The grinding checks, run by ../test.sh inside its container with the build folder as $1: test.cpp, the controller
# stepped value by value on a motor that only counts; routine-test.cpp, the routine above it and the portafilter
# detection; gbs-test.cpp, Grind by Sync's rule.
set -eu
$1/coffee-grinding-test
$1/coffee-routine-test
$1/coffee-gbs-test
