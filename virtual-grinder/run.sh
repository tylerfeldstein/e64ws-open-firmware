#!/bin/sh
# The virtual grinder: our control program and the web app's server on a made-up board in a container, for the web
# app's development (inside.sh says what runs there). Its API is on this Mac at 127.0.0.1:8088, where ../programs/app/ui's
# development server sends /api.
#
#   sh virtual-grinder/run.sh start [HOURS]   built from the folder as it is now, and started; at most HOURS (12)
#   sh virtual-grinder/run.sh restart [HOURS] stopped, built again from what changed, and started
#   sh virtual-grinder/run.sh stop
#   sh virtual-grinder/run.sh logs            what it has said
#   sh virtual-grinder/run.sh weight GRAMS    GRAMS on its scale
#   sh virtual-grinder/run.sh check           what it would run, touching nothing
#
# A made-up update package for its update page: python3 -I virtual-grinder/package.py VERSION FILE [MB].
# Its SWUpdate takes any package not older than the version running, signed or not; the grinder's takes only those signed with my key.
# Its serial number, so the web app's password until another is set, is 4400123456. HTTPS is on 127.0.0.1:8443.
#
# COFFEE_UI names a built app (programs/app/ui/dist) for coffee-app to serve as on the grinder. The build and the
# sources are kept in the Docker volume coffee-virtual-grinder, so a start after the first builds only what changed.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
firmware=$(cd "$here/.." && pwd)
name=coffee-virtual-grinder
image=coffee-virtual-grinder
port=${COFFEE_VIRTUAL_PORT:-8088}

started() {
	for w in $(seq 1 600); do  # at most 10 minutes: a first build fetches and builds everything
		docker logs $name 2>&1 | grep -q '^== ready' && return 0
		docker ps -q -f name=^$name\$ | grep -q . || { docker logs $name 2>&1 | tail -n 30; echo "the virtual grinder ended" >&2; return 1; }
		sleep 1
	done
	echo "not ready after 10 minutes" >&2
	return 1
}

start() {
	hours=${1:-12}
	case "$hours" in *[!0-9]*|"") echo "HOURS is a whole number" >&2; exit 2 ;; esac
	timeout 600 docker build -q -t $image "$here" > /dev/null
	ui=
	if [ -n "${COFFEE_UI:-}" ]; then
		[ -f "$COFFEE_UI/index.html" ] || { echo "COFFEE_UI has no index.html: $COFFEE_UI" >&2; exit 2; }
		ui="-v $(cd "$COFFEE_UI" && pwd):/ui:ro"
	fi
	# shellcheck disable=SC2086
	docker run -d --rm --init --name $name -p 127.0.0.1:$port:8080 -p 127.0.0.1:$((port + 355)):8443 -v "$firmware":/src:ro -v coffee-virtual-grinder:/cache \
		$ui $image sh /src/virtual-grinder/inside.sh "$hours" > /dev/null
	started
	echo "the virtual grinder: http://127.0.0.1:$port/api/state"
}

stop() { docker ps -q -f name=^$name\$ | grep -q . && timeout 60 docker stop -t 10 $name > /dev/null || true; }

case "${1:-}" in
	start) shift; start "$@" ;;
	restart) shift; stop; start "$@" ;;
	stop) stop ;;
	logs) docker logs $name 2>&1 | tail -n 100 ;;
	weight)
		case "${2:-}" in ""|*[!0-9.]*) echo "weight GRAMS" >&2; exit 2 ;; esac
		docker exec $name sh -c "echo $2 > /virtual/grams" ;;
	check) echo "image $image from $here, container $name, port 127.0.0.1:$port, firmware $firmware read-only, ui ${COFFEE_UI:-none}" ;;
	*) sed -n '2,17p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
