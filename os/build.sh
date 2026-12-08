#!/bin/sh
# Builds the grinder's system with Buildroot 2026.11 in a throwaway container. The build tree lives in the
# Docker volume coffee-buildroot, so a second build takes only what changed; the images come out in out/. The public
# half of ~/.config/coffee/grinder-key goes into the image as the one key root signs in with over SSH, and the public
# half of ~/.config/coffee/swupdate-key.pem as the one key an update package is verified with.
#
#   sh os/build.sh          the whole system (the first time, an hour or two: run it in the background), the web
#                                    app built first into out/ui
#   sh os/build.sh programs only our programs, from ../programs, into out/programs/: to try one on the
#                                    grinder over SSH while our system is up, without a new image
#   sh os/build.sh shell    a shell in the container, the build tree at /build
set -eu

leaf=$(cd "$(dirname "$0")" && pwd)
firmware=$(cd "$leaf/.." && pwd)
version=2026.11
commit=fdd5941e9753447802dc5fdcd67da3fc31f86659   # the commit the tag $version names [gitlab.com/buildroot.org, 2026-12-03]
volume=coffee-buildroot

if [ "${1:-}" = --inside ]; then
	apt-get update -qq >/dev/null
	DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends build-essential file wget cpio unzip rsync bc \
		python3 git perl ca-certificates libssl-dev bzip2 xz-utils patch >/dev/null
	cd /build
	if [ ! -d buildroot ]; then
		git -c advice.detachedHead=false clone -q --depth 1 -b "$version" https://gitlab.com/buildroot.org/buildroot.git buildroot
	fi
	# Buildroot's own package folders, as its tag has them, before anything else: newer-packages/ below changes them.
	git -C buildroot checkout -q -- package
	# Another Buildroot in the volume: moved to $version, and the build tree started afresh, as Buildroot asks.
	if [ "$(git -C buildroot rev-parse HEAD)" != "$commit" ]; then
		git -C buildroot fetch -q --depth 1 origin tag "$version" && git -c advice.detachedHead=false -C buildroot checkout -q "$commit"
	fi
	[ "$(git -C buildroot rev-parse HEAD)" = "$commit" ] || { echo "Buildroot is not $version at $commit" >&2; exit 1; }
	# Packages newer than Buildroot $version pins: the newest stable of everything [my decision], a release
	# Buildroot has not taken yet being no reason to stay behind. Each folder of newer-packages/ is named as Buildroot's
	# package and holds its version and its hash file, which replace Buildroot's; its .mk is kept, with only the version
	# changed. A BR2_EXTERNAL cannot do this itself: Buildroot evaluates its own packages before the external's .mk files.
	for new in /src/os/newer-packages/*/; do
		name=$(basename "$new"); var=$(echo "$name" | tr 'a-z-' 'A-Z_')
		sed -i "s/^${var}_VERSION = .*/${var}_VERSION = $(cat "$new/version")/" "buildroot/package/$name/$name.mk"
		grep -qx "${var}_VERSION = $(cat "$new/version")" "buildroot/package/$name/$name.mk" || { echo "$name: no ${var}_VERSION in Buildroot's $name.mk" >&2; exit 1; }
		cp "$new/$name.hash" "buildroot/package/$name/$name.hash"
	done
	[ "$(cat /build/out/coffee-buildroot 2>/dev/null)" = "$commit" ] || { rm -rf /build/out; mkdir -p /build/out; echo "$commit" > /build/out/coffee-buildroot; }
	export FORCE_UNSAFE_CONFIGURE=1 COFFEE_AUTHORIZED_KEYS=/src-out/authorized_keys COFFEE_SWUPDATE_PUBLIC_KEY=/src-out/swupdate-public.pem COFFEE_UI=/src-out/ui
	make -s -C buildroot O=/build/out BR2_EXTERNAL=/src/os coffee_defconfig
	# Buildroot builds a package only once, so an option of it changed in configs/ (util-linux's setpriv, say) would
	# never reach the image: each package whose options differ from the last build's, as out/coffee-config keeps them,
	# is taken afresh. A package's options are named after it, BR2_PACKAGE_UTIL_LINUX_SETPRIV for util-linux: the
	# longest name that is a package folder is the one.
	if [ -s /build/out/coffee-config ]; then
		for var in $(grep -h '^BR2_PACKAGE_\|^# BR2_PACKAGE_' /build/out/.config /build/out/coffee-config | sort | uniq -u \
				| sed -e 's/^# //' -e 's/[= ].*//' -e 's/^BR2_PACKAGE_//' | sort -u); do
			name=$(echo "$var" | tr 'A-Z_' 'a-z-')
			while [ -n "$name" ]; do
				if [ -d "buildroot/package/$name" ] || [ -d "/src/os/package/$name" ]; then echo "$name"; break; fi
				case $name in *-*) name=${name%-*} ;; *) name= ;; esac
			done
		done | sort -u > /tmp/changed
		for name in $(cat /tmp/changed); do
			echo "== $name: its options changed, taken afresh"
			make -s -C buildroot O=/build/out "$name-dirclean"
		done
	fi
	# Our programs, their files in /usr/share and the overlay's scripts are the only coffee-* in the image, and all are put
	# back by every build: taken out first, so that what is gone from ../programs is gone from the image too, not left by
	# an older build.
	rm -rf /build/out/target/usr/bin/coffee-* /build/out/target/usr/share/coffee-*
	if [ "${2:-}" = programs ]; then
		make -s -C buildroot O=/build/out coffee-programs-dirclean > /src-out/build.log 2>&1
		make -C buildroot O=/build/out coffee-programs >> /src-out/build.log 2>&1 || { tail -n 40 /src-out/build.log; exit 1; }
		rm -rf /src-out/programs && mkdir -p /src-out/programs
		cp /build/out/target/usr/bin/coffee-* /src-out/programs/
		ls /src-out/programs
		exit 0
	fi
	# Buildroot builds a package only once. Ours are taken afresh from the folder each time, and the kernel is
	# configured and built again, so that a change to board/linux.fragment or to the device tree is in the image; when
	# board/linux-patches has changed, the kernel is taken afresh from its source, since Buildroot patches it only then.
	patches=$(cat /src/os/board/linux-patches/*.patch | sha256sum | cut -d' ' -f1)
	kernel=linux-reconfigure
	[ "$(cat /build/out/coffee-linux-patches 2>/dev/null)" = "$patches" ] || kernel=linux-dirclean
	make -s -C buildroot O=/build/out coffee-programs-dirclean coffee-panel-dirclean coffee-esp-hosted-dirclean $kernel > /src-out/build.log 2>&1 \
		|| { tail -n 40 /src-out/build.log; exit 1; }
	# The whole log goes to out/build.log; a failed make stops here, its last lines shown.
	make -C buildroot O=/build/out >> /src-out/build.log 2>&1 || { tail -n 40 /src-out/build.log; exit 1; }
	echo "$patches" > /build/out/coffee-linux-patches
	# rcS starts our programs as their own users with util-linux's setpriv, by its path; BusyBox's cannot change the user.
	[ -f /build/out/target/usr/bin/setpriv ] && [ ! -L /build/out/target/usr/bin/setpriv ] \
		|| { echo "no util-linux setpriv at /usr/bin/setpriv: our programs could not start as their own users" >&2; exit 1; }
	cp /build/out/.config /build/out/coffee-config
	cp /build/out/images/rootfs.ext4.gz /build/out/images/rollback.scr /build/out/images/sha256sums /build/out/images/zImage \
		/build/out/images/stm32mp151a-hem-hsg-hmi-p01.dtb /build/out/images/version /src-out/
	exit 0
fi

mkdir -p "$leaf/out"
key=$HOME/.config/coffee/grinder-key.pub
[ -s "$key" ] || { echo "No $key: the image needs the public key root signs in with over SSH" >&2; exit 1; }
cp "$key" "$leaf/out/authorized_keys"
# The public half of the update's signing key, taken from the private one by OpenSSL; the private one is never copied.
signing=$HOME/.config/coffee/swupdate-key.pem
[ -s "$signing" ] || { echo "No $signing: the image needs the public half of the key updates are signed with" >&2; exit 1; }
openssl pkey -in "$signing" -pubout -out "$leaf/out/swupdate-public.pem" < /dev/null 2> /dev/null \
	|| { echo "OpenSSL could not take the public half of $signing" >&2; exit 1; }
# The web app (../programs/app/ui), built under Node's LTS in a container of its own, each version as its lockfile pins
# it, into out/ui; each text file beside its .gz, which coffee-app serves to a browser that takes gzip. Nothing of Node
# goes into the image. npm's cache is kept in the volume coffee-app-npm.
build_ui() {
	rm -rf "$leaf/out/ui" && mkdir -p "$leaf/out/ui"
	timeout 900 docker run --rm -v "$firmware/programs/app/ui":/ui:ro \
		-v "$firmware/programs/screen/art/icons/Recipes":/art:ro -e COFFEE_ART=/art -v "$leaf/out/ui":/out -v coffee-app-npm:/root/.npm \
		node:26.14.0-trixie-slim sh -c '
			set -e
			mkdir /w && cd /ui && tar cf - --exclude=./node_modules --exclude=./dist . | tar xf - -C /w && cd /w
			npm ci --no-audit --no-fund --loglevel=error
			npm run build > /dev/null
			cp -r dist/. /out/
			find /out -type f \( -name "*.html" -o -name "*.js" -o -name "*.css" -o -name "*.svg" -o -name "*.txt" -o -name "*.json" \) -exec gzip -k -9 -n {} +' \
		|| { echo "the web app did not build" >&2; exit 1; }
	[ -s "$leaf/out/ui/index.html" ] || { echo "the web app's build has no index.html" >&2; exit 1; }
}
case "${1:-}" in
	"") build_ui && exec timeout 10800 docker run --rm -v "$volume":/build -v "$firmware":/src:ro -v "$leaf/out":/src-out debian:trixie-slim sh /src/os/build.sh --inside ;;
	programs) exec timeout 1800 docker run --rm -v "$volume":/build -v "$firmware":/src:ro -v "$leaf/out":/src-out debian:trixie-slim sh /src/os/build.sh --inside programs ;;
	shell) exec docker run --rm -it -v "$volume":/build -v "$firmware":/src:ro -v "$leaf/out":/src-out debian:trixie-slim bash ;;
	*) sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
