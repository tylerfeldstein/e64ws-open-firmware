#!/bin/sh
# Reach our system on the grinder, while it is up in slot B, over SSH with your key: the counterpart of
# stock.py, which reaches the stock system through its web login.
#
#   sh firmware/reach/ours.sh 'a shell script'   run it as root; what it prints comes back. At most COFFEE_SECONDS (60)
#   sh firmware/reach/ours.sh --put FILE         copy FILE to /tmp on the grinder, executable, and say its sum
#
# The key is ~/.config/coffee/grinder-key, the one whose public half the image was built with. The grinder's host key is
# accepted at the first connection and kept in ~/.config/coffee/grinder-known-hosts from then on. COFFEE_GRINDER names
# another address.
set -eu

host=${COFFEE_GRINDER:-10.250.250.105}
seconds=${COFFEE_SECONDS:-60}
[ "$seconds" -le 300 ] || { echo "COFFEE_SECONDS is at most 300" >&2; exit 2; }
ssh() {
	timeout "$seconds" command ssh -i "$HOME/.config/coffee/grinder-key" -o IdentitiesOnly=yes -o BatchMode=yes \
		-o ConnectTimeout=10 -o StrictHostKeyChecking=accept-new -o UserKnownHostsFile="$HOME/.config/coffee/grinder-known-hosts" \
		"root@$host" "$@"
}

case "${1:-}" in
	--put)
		[ -f "${2:-}" ] || { echo "no file ${2:-}" >&2; exit 2; }
		name=$(basename "$2")
		ssh "cat > /tmp/$name && chmod 0755 /tmp/$name && sha256sum /tmp/$name" < "$2"
		echo "here:  $(shasum -a 256 "$2" | cut -d ' ' -f 1)"
		;;
	"" | -h | --help) sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
	*) ssh "$1" ;;
esac
