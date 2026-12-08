#!/bin/sh
# Builds our programs for Linux in a throwaway container, with the sources sources.sh fetches at the commits our
# Buildroot packages pin, and runs each program's checks:
# the test.sh of bringup/, module/, wifi/, adjustment/, scale/, grind/, grinding/, control/, screen/, app/ and ares/, on the made-up trees of trees.sh. Every check works on made-up files and touches nothing.
#
#   sh programs/test.sh
set -eu

firmware=$(cd "$(dirname "$0")/.." && pwd)

if [ "${1:-}" = --inside ]; then
	apt-get update -qq >/dev/null && DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends \
		g++ gcc cmake make linux-libc-dev git ca-certificates libprotobuf-c-dev nlohmann-json3-dev libsqlite3-dev libssl-dev patch python3 >/dev/null
	. /src/programs/sources.sh
	sources /tmp
	configure /tmp /tmp/build
	cmake --build /tmp/build -j "$(nproc)" >/dev/null
	ok=0
	for program in ${COFFEE_PROGRAMS:-bringup module wifi adjustment scale grind grinding control screen app ares bookoo}; do
		echo "== $program"
		sh /src/programs/$program/test.sh /tmp/build || ok=1
	done
	exit $ok
fi

timeout 600 docker run --rm -e COFFEE_PROGRAMS -v "$firmware":/src:ro debian:trixie-slim sh /src/programs/test.sh --inside
