#!/bin/sh
# The offline proof of the grinder's login flaw: the vendor's own checkLogin.php builds a shell command
# around the role it is given, and a role with a quote in it runs what follows.
#
#   sh firmware/reach/proof/run.sh stock/original/app
#
# The argument is the stock application partition, as a downloaded package was exploded into it. It is
# the vendor's, so it is in no repository: fetch the package and explode it first. The vendor's
# unmodified checkLogin.php runs in a throwaway PHP container with exec() replaced by a stub that only
# records the command. The recorded command is then played to a shell inside that container, where
# sudo and sqlite3 do not exist and the network is off. Nothing here talks to a grinder, and the only
# thing the injected command can do is create a marker file in the container.
#
# The proof passes when a role with no quote in it does nothing (a case that must fail) and a role with
# one creates the marker. The exit status says which.

set -eu

[ $# -eq 1 ] || { sed -n '2,5p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
# The container needs the folder's absolute path.
app=$(cd "$1" && pwd)
[ -f "$app/www/checkLogin.php" ] || { echo "no checkLogin.php under $app/www: is that the stock application partition?" >&2; exit 2; }

# Docker's own exit status decides, so its output is captured first. What is printed is the last
# line of a case, which says whether the marker appeared.
marker() {
	if ! output=$(timeout 120 docker run --rm --network none \
		-v "$app/www":/www:ro -v "$here":/proof:ro \
		php:8.4-cli php -d disable_functions=exec /proof/check-login.php "$1" 2>&1); then
		printf '%s\n' "$output" | grep -v -E "^(Warning|Deprecated): " | grep -v '^$' || true
		echo 'the case itself failed: the harness is broken, so the proof shows nothing'
		return 1
	fi
	printf '%s\n' "$output" | grep -E '^(marker file exists afterwards:|checkLogin\(\) ran no command)'
}

echo '=== a role with no quote in it: the marker must not appear ==='
case "$(marker "Owner")" in
	'marker file exists afterwards: no') echo '  it did not' ;;
	*) echo '  the marker appeared, or the case failed'; exit 1 ;;
esac

echo '=== a role with a quote in it: the marker must appear ==='
case "$(marker "x'; touch /tmp/coffee-proof-marker; '")" in
	'marker file exists afterwards: YES') echo '  the injected command ran' ;;
	*) echo '  the injected command did not run: this checkLogin.php may have the flaw mended'; exit 1 ;;
esac

echo 'the proof holds'
