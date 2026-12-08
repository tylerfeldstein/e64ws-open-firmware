# The sources our programs build with beside Debian's packages, each at the commit its Buildroot package pins
# (../os/package/coffee-*/): ESP-Hosted, LVGL, Mongoose. Sourced by test.sh and by
# ../virtual-grinder/inside.sh inside their containers, with the firmware folder at /src.
#
#   sources DIR      each one fetched into DIR/NAME, unless it is there already
#   configure DIR BUILD   cmake for our programs in BUILD, with the sources in DIR

pinned() { sed -n "s/^COFFEE_$1_VERSION = //p" /src/os/package/coffee-$2/coffee-$2.mk; }

fetch() {  # fetch DIR URL COMMIT
	[ -d "$1/.git" ] && [ "$(git -C "$1" rev-parse HEAD)" = "$3" ] && return 0
	rm -rf "$1"
	git init -q "$1"
	git -C "$1" fetch -q --depth 1 "$2" "$3"
	git -C "$1" checkout -q FETCH_HEAD
}

sources() {
	fetch "$1/esp-hosted" https://github.com/espressif/esp-hosted.git "$(pinned ESP_HOSTED esp-hosted)"
	fetch "$1/lvgl" https://github.com/lvgl/lvgl.git "$(pinned LVGL lvgl)"
	fetch "$1/mongoose" https://github.com/cesanta/mongoose.git "$(pinned MONGOOSE mongoose)"
}

configure() {
	cmake -S /src/programs -B "$2" -DESP_HOSTED_SOURCE="$1/esp-hosted" -DLVGL_SOURCE="$1/lvgl" \
		-DMONGOOSE_SOURCE="$1/mongoose" >/dev/null
}
