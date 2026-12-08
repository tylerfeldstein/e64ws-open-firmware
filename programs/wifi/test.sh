#!/bin/sh
# coffee-wifi's checks, run by ../test.sh inside its container with the build folder as $1. Made-up settings in the
# stock's wifiConfig.json shape, read with --dry-run, which touches nothing; the network's name and password must
# never appear in what it says, nor any password. Then cases that must fail: settings it must refuse, a board with no
# GPIOD, where it must stop before it loads anything, and settings applied or a scan asked for with no driver loaded.
set -eu
build=$1
dir=/tmp/wifi
mkdir -p $dir
ok=0
name=made-up-network-name
secret=made-up-password-1234

settings() { printf '%s\n' "$1" > $dir/wifiConfig.json; }
try() {  # try <expected exit> <what> [arguments]
	want=$1; what=$2; shift 2
	set +e; $build/coffee-wifi --settings $dir/wifiConfig.json "$@" > $dir/out.txt 2>&1; got=$?; set -e
	if [ $got = "$want" ]; then echo "ok    $what (exit $got)"; else echo "FAIL  $what: exit $got, not $want"; sed 's/^/      /' $dir/out.txt; ok=1; fi
	if grep -qF -e "$secret" -e "$name" $dir/out.txt; then echo "FAIL  $what: the network's name or password was printed"; ok=1; fi
}
says() {
	if grep -qF -- "$1" $dir/out.txt; then echo "ok    says: $1"; else echo "FAIL  does not say: $1"; sed 's/^/      /' $dir/out.txt; ok=1; fi
}

settings '{"mode":"Sta","staSsid":"'$name'","staPassword":"'$secret'","staDhcp":true,"apSsid":"x","apPassword":"y","apIp":"192.168.4.1"}'
try 0 "a station with DHCP" --dry-run
says "settings.mode = Sta"
says "settings.network = set"
says "settings.password = set"
says "settings.addressing = DHCP"

settings '{"mode":"ApSta","apSsid":"E64WS-1234","apPassword":"king1234","apIp":"192.168.4.1","staSsid":"'$name'","staPassword":"'$secret'","staDhcp":false,"staStaticIp":"192.168.1.50","staStaticNetmask":"255.255.255.0","staStaticGateway":"192.168.1.1","staStaticDns":"192.168.1.1"}'
try 0 "a station with a static address, beside an access point" --dry-run
says "settings.addressing = 192.168.1.50/24 via 192.168.1.1"
says "dry_run = would reset the module, load esp32_sdio, start the access point and dnsmasq, join"

# The access point: its name and password from the settings, or, with none, its name E64WS- and the board's serial
# number (a made-up device tree), cut to the 17 bytes the stock sends, and its password ours, never the stock's
# "king" and the serial's end; its password never printed.
mkdir -p $dir/tree/sys/firmware/devicetree/base/hde
printf '00:11:22:33:44:55:66:77\000' > $dir/tree/sys/firmware/devicetree/base/hde/sernr
settings '{"mode":"Ap","apSsid":"","apPassword":"","apIp":""}'
try 0 "an access point with our name, from the serial number, and the stock's address" --root $dir/tree --dry-run
says 'settings.access_point = "E64WS-00112233445", WPA2, 192.168.4.1/24'
says "settings.access_point.dhcp = 192.168.4.10 to 192.168.4.250, 5 minutes"
says "settings.access_point.password = ours"
says "access_point.password = none kept yet: would make ours"
[ ! -e $dir/tree/var/lib/coffee/ap-password ] && echo "ok    a dry run makes no password" || { echo "FAIL  a dry run made a password"; ok=1; }
settings '{"mode":"Ap","apSsid":"Maker-0011223344556677","apPassword":"","apIp":""}'
try 0 "the stock's own name, kept in settings brought over from it, is taken as none" --root $dir/tree --dry-run
says 'settings.access_point = "E64WS-00112233445", WPA2, 192.168.4.1/24'
settings '{"mode":"Ap","apSsid":"MakerHsg-00112233","apPassword":"","apIp":""}'
try 0 "  and so is that name cut to 17 bytes, as the stock sends it" --root $dir/tree --dry-run
says 'settings.access_point = "E64WS-00112233445", WPA2, 192.168.4.1/24'
settings '{"mode":"Ap","apSsid":"Shop-00112233","apPassword":"","apIp":""}'
try 0 "  but a name of its own ending in the serial's start, not cut, is kept" --root $dir/tree --dry-run
says 'settings.access_point = "Shop-00112233", WPA2, 192.168.4.1/24'
settings '{"mode":"Ap","apSsid":"","apPassword":"king6677","apIp":""}'
try 0 "the stock's own password, from the serial's end, is taken as none" --root $dir/tree --dry-run
says "settings.access_point.password = ours"
if grep -q king $dir/out.txt; then echo "FAIL  the access point's password was printed"; ok=1; else echo "ok    the access point's password is not printed"; fi
settings '{"mode":"Ap","apSsid":"my-own-access-point","apPassword":"'$secret'","apIp":"10.0.7.1"}'
try 0 "an access point of its own settings" --dry-run
says 'settings.access_point = "my-own-access-poi", WPA2, 10.0.7.1/24'
says "settings.access_point.dhcp = 10.0.7.10 to 10.0.7.250, 5 minutes"
settings '{"mode":"Ap","apSsid":"open-one","apPassword":"","apIp":"192.168.4.1"}'
try 0 "an access point with no password of its own takes ours, never open" --dry-run
says 'settings.access_point = "open-one", WPA2'
says "settings.access_point.password = ours"
settings '{"mode":"Ap","apSsid":"x","apPassword":"king6677","apIp":"192.168.4.1"}'
try 0 "a password the settings give wins" --dry-run
says "settings.access_point.password = the settings' own"
try 0 "a scan touches nothing in a dry run" --scan --dry-run

settings '{"mode":"Off","staSsid":"'$name'","staPassword":"'$secret'","staDhcp":true}'
try 2 "mode Off joins nothing" --dry-run

# Settings it must refuse.
settings '{"mode":"Sta","staSsid":'
try 1 "broken JSON is refused" --dry-run
says "settings = FAILED: $dir/wifiConfig.json: not a JSON object"
settings '{"mode":"Sideways","staSsid":"'$name'"}'
try 1 "an unknown mode is refused" --dry-run
settings '{"mode":"Sta","staSsid":"0123456789abcdef0123456789abcdef","staPassword":"'$secret'","staDhcp":true}'
try 1 "a name of 32 bytes is refused" --dry-run
settings '{"mode":"Sta","staSsid":"'$name'","staPassword":"'$secret'","staDhcp":false,"staStaticIp":"192.168.1.500","staStaticNetmask":"255.255.255.0","staStaticGateway":"192.168.1.1"}'
try 1 "a static address that is not one is refused" --dry-run
try 1 "missing settings are refused" --settings $dir/none.json --dry-run
settings '{"mode":"Ap","apSsid":"x","apPassword":"short","apIp":"192.168.4.1"}'
try 1 "an access point's password under 8 bytes is refused" --dry-run
settings '{"mode":"Ap","apSsid":"x","apPassword":"","apIp":"192.168.4.0"}'
try 1 "an access point at a network's own address is refused" --dry-run
settings '{"mode":"Ap","apSsid":"","apPassword":"","apIp":""}'
try 1 "an access point with no name and no serial number is refused" --root $dir/empty --dry-run
try 1 "--apply and --scan together are refused" --apply --scan --dry-run

# Not a dry run, on a board with no GPIOD: it must stop at the reset and load nothing.
mkdir -p $dir/tree/sys/bus/gpio/devices $dir/tree/dev
settings '{"mode":"Sta","staSsid":"'$name'","staPassword":"'$secret'","staDhcp":true}'
mkdir -p $dir/tree/var/lib/coffee
try 1 "no GPIOD stops it at the reset" --root $dir/tree
says "module.reset = FAILED: no gpiochip labelled GPIOD"
# Ours made at the first start, before anything else, whatever the mode: 16 letters and digits, mode 0600, kept.
says "access_point.password = ours, kept in /var/lib/coffee/ap-password"
p1=$(cat $dir/tree/var/lib/coffee/ap-password)
printf '%s' "$p1" | grep -qx '[abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789]\{16\}' && [ "$(stat -c %a $dir/tree/var/lib/coffee/ap-password)" = 600 ] \
	&& echo "ok    ours: 16 letters and digits, mode 0600" || { echo "FAIL  ours: '$(printf '%s' "$p1" | wc -c)' characters, mode $(stat -c %a $dir/tree/var/lib/coffee/ap-password)"; ok=1; }
case "$p1" in *king*|*6677*|*00112233*) echo "FAIL  ours is made of the serial number"; ok=1;; *) echo "ok    ours is not made of the serial number";; esac
if grep -qF "$p1" $dir/out.txt; then echo "FAIL  ours was printed"; ok=1; else echo "ok    ours is not printed"; fi
try 1 "and at the next start" --root $dir/tree
[ "$(cat $dir/tree/var/lib/coffee/ap-password)" = "$p1" ] && echo "ok    ours is kept, not made again" || { echo "FAIL  ours was made again"; ok=1; }
rm -rf $dir/tree2; mkdir -p $dir/tree2/var/lib/coffee $dir/tree2/sys/bus/gpio/devices $dir/tree2/dev
try 1 "another grinder" --root $dir/tree2
[ "$(cat $dir/tree2/var/lib/coffee/ap-password)" != "$p1" ] && echo "ok    another grinder's is its own" || { echo "FAIL  two grinders made the same"; ok=1; }
if grep -q "^driver" $dir/out.txt || [ -e $dir/tree/dev/esps0 ]; then echo "FAIL  it went on past the reset"; ok=1; else echo "ok    nothing after the reset was tried"; fi
# Settings applied with no driver loaded: it must stop before it asks the module anything.
try 1 "--apply with no driver loaded stops" --root $dir/tree --apply
says "control = FAILED: /dev/esps0 does not open: the driver is not loaded"
try 1 "--scan with no driver loaded stops" --root $dir/tree --scan
exit $ok
