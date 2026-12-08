#!/bin/sh
# Checks reach/stock.py against a made-up stock grinder on this computer (test/grinder.py): its login
# runs what the role field lets in, as the vendor's checkLogin.php does, and stock.py brings the
# output back. The vendor's own checkLogin.php is tried by proof/run.sh. Nothing here reaches a
# grinder. The cases that must fail are marked so, and the check fails when one of them passes.

set -eu

here=$(cd "$(dirname "$0")" && pwd)
stock="$here/stock.py"
work=$(mktemp -d)
port=$(python3 -I -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1]); s.close()')
grinder=""
trap ' [ -n "$grinder" ] && kill "$grinder" 2> /dev/null; rm -r "$work"' EXIT

ok() { echo "  ok: $1"; }
refused() {  # the command must fail, and say why
	label=$1; shift
	if out=$("$@" 2>&1); then echo "  NOT REFUSED, and must be: $label"; echo "$out"; exit 1; fi
	case "$out" in *"not found"*|*"Traceback"*|*"SyntaxError"*) echo "  $label: the check itself went wrong:"; echo "$out"; exit 1;; esac
	ok "refused: $label: $(printf '%s\n' "$out" | tail -n 1 | cut -c1-110)"
}

echo '== without --approved, nothing is sent'
refused "no approval" python3 -I "$stock" --host 127.0.0.1 --port "$port" --command 'id'
refused "no script" python3 -I "$stock" --approved --host 127.0.0.1 --command '  '
refused "a script too long" python3 -I "$stock" --approved --host 127.0.0.1 --command "$(head -c 6001 /dev/zero | tr '\0' x)"
refused "no timeout bound" python3 -I "$stock" --approved --host 127.0.0.1 --timeout 301 --command id

echo '== --show prints what would be sent, and sends nothing: no grinder is running yet'
body=$(python3 -I "$stock" --show --host 127.0.0.1 --listener 192.0.2.1:8000 --command 'echo shown')
role=$(printf '%s' "$body" | python3 -I -c 'import json, sys; print(json.load(sys.stdin)["userRole"])')
wrapped=$(printf '%s' "$role" | sed -E "s/^x'; echo (.*) \| base64 -d \| sudo sh; '$/\1/" | base64 -d)
	case "$wrapped" in *'echo shown'*'http://192.0.2.1:8000/'*) ok "the script, wrapped, as the role field, the listener in it";; *) echo "  wrong wrapper:"; echo "$wrapped"; exit 1;; esac
	case "$body" in *'"password": "x"'*) ok "the login's two fields";; *) echo "  wrong body: $body"; exit 1;; esac

echo '== against the made-up grinder'
openssl req -x509 -newkey rsa:2048 -nodes -subj /CN=localhost -days 1 -keyout "$work/key.pem" -out "$work/cert.pem" > /dev/null 2>&1
python3 -I "$here/test/grinder.py" "$work/cert.pem" "$work/key.pem" "$port" > "$work/grinder.log" 2>&1 &
grinder=$!
for i in $(seq 50); do grep -q listening "$work/grinder.log" && break; sleep 0.1; done
grep -q listening "$work/grinder.log" || { echo 'the made-up grinder did not start:'; cat "$work/grinder.log"; exit 1; }

out=$(timeout 60 python3 -I "$stock" --approved --host 127.0.0.1 --port "$port" --listener 127.0.0.1:0 --command 'id -u; echo hello from the grinder' 2>"$work/err")
	case "$out" in *'hello from the grinder'*'--- exit 0 ---'*) ok "a script's output comes back, exit 0";; *) echo "  wrong output:"; echo "$out"; cat "$work/err"; exit 1;; esac
	grep -q '^\[reply from 127.0.0.1\]$' "$work/err" || { echo '  the sender was not said'; cat "$work/err"; exit 1; }
	# That the script runs as root is the grinder's sudo, not this check's: the made-up grinder runs it as this user.
	[ "$(printf '%s\n' "$out" | head -n 1)" = "$(id -u)" ] || { echo "  the first line is not id -u as the made-up grinder prints it: $out"; exit 1; }

out=$(printf '%s\n' 'echo from standard input' | timeout 60 python3 -I "$stock" --approved --host 127.0.0.1 --port "$port" --listener 127.0.0.1:0 2>/dev/null)
	case "$out" in *'from standard input'*) ok "a script from standard input";; *) echo "  wrong output: $out"; exit 1;; esac

echo '== a script that fails: stock.py must fail'
refused "exit 3" timeout 60 python3 -I "$stock" --approved --host 127.0.0.1 --port "$port" --listener 127.0.0.1:0 --command 'echo before the failure; exit 3'

echo '== a grinder that does not answer: refused within the bound'
closed=$(python3 -I -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1]); s.close()')
start=$(date +%s)
refused "no grinder there" timeout 40 python3 -I "$stock" --approved --host 127.0.0.1 --port "$closed" --listener 127.0.0.1:0 --timeout 3 --command id
took=$(( $(date +%s) - start ))
[ "$took" -le 30 ] || { echo "  it took ${took}s: not bounded"; exit 1; }

kill "$grinder" 2> /dev/null; wait "$grinder" 2> /dev/null || true; grinder=""
cat "$work/grinder.log"
# Three scripts were sent to it: no more, so every refusal above sent nothing.
grep -qx 'logins asked: 3' "$work/grinder.log" || { echo '  not the three logins the check sent'; exit 1; }

echo 'reach/test.sh: all passed'
