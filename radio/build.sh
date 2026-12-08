#!/bin/sh
# The radio module's firmware of ours: Espressif's ESP-Hosted FG slave, at the same commit as the grinder's host driver
# (../os/package/coffee-esp-hosted/coffee-esp-hosted.mk), with the stock module's JSON line and nozzle light added
# (components/coffee, hooked in by app-main.patch), BLE added beside Wi-Fi, and built to the grinder module's own
# partition table and flash settings. Built in Espressif's ESP-IDF v5.0.9 container, pinned by digest.
#
#   radio/build.sh [--dry-run] [--source DIR] [--bench-line]       run from the repository root
#
# Out: radio/out/coffee-radio.bin, the app alone, for 0x10000 on the grinder's module (coffee-module write
# FILE 0x10000); and radio/out/bench/, a bootloader and table for a bench ESP32 that has neither.
# The ESP-Hosted source is cloned once into out/esp-hosted and checked against the pinned commit; --source DIR takes
# instead an unpacked archive of that commit, whose folder name must end in the commit.
# --bench-line: for a bench board only, into out/bench-line/: the JSON line on its USB serial, UART0, with the
# console off, so that a Mac can speak it (line-test.py). --dry-run: says what it would do and runs nothing. Bounded: the clone 300 s, the build 1200 s.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=$here/out
image=espressif/idf:v5.0.9@sha256:4a6afd6fc0eb3b86350c1ace99eafaaf1b0c7751fe7fd7b61109e3202a89e2ea
mk=$here/../os/package/coffee-esp-hosted/coffee-esp-hosted.mk
commit=$(sed -n 's/^COFFEE_ESP_HOSTED_VERSION = //p' "$mk")
site=$(sed -n 's/^COFFEE_ESP_HOSTED_SITE = //p' "$mk")
[ ${#commit} -eq 40 ] || { echo "build.sh: no pinned commit in $mk" >&2; exit 1; }
dry=no
bench_line=no
source=
while [ $# -gt 0 ]; do
    case $1 in
        --dry-run) dry=yes; shift ;;
        --bench-line) bench_line=yes; shift ;;
        --source) [ $# -ge 2 ] || { echo "build.sh: --source needs a folder" >&2; exit 2; }; source=$2; shift 2 ;;
        *) echo "usage: build.sh [--dry-run] [--source DIR] [--bench-line]" >&2; exit 2 ;;
    esac
done
if [ -n "$source" ]; then
    case $(basename "$source") in *"$commit") ;; *) echo "build.sh: $source is not named for $commit" >&2; exit 1 ;; esac
    [ -d "$source/esp_hosted_fg/esp/esp_driver/network_adapter" ] || { echo "build.sh: $source holds no esp_hosted_fg" >&2; exit 1; }
fi
if [ $dry = yes ]; then
    [ -n "$source" ] && echo "would take ESP-Hosted from $source" || echo "would clone $site at $commit into $out/esp-hosted, unless there already"
    echo "would copy its network_adapter into $out/work, apply app-main.patch, add components/coffee, partitions.csv, coffee.defaults"
    echo "would build in $image"
    [ $bench_line = yes ] && echo "would write $out/bench-line/, the line on UART0" || echo "would write $out/coffee-radio.bin and $out/bench/"
    exit 0
fi
mkdir -p "$out"
if [ -n "$source" ]; then
    tree=$source
else
tree=$out/esp-hosted
if [ ! -d "$out/esp-hosted/.git" ]; then
    rm -rf "$out/esp-hosted"
    timeout 300 git clone --quiet --filter=blob:none --no-checkout "$site" "$out/esp-hosted"
    git -C "$out/esp-hosted" -c advice.detachedHead=false checkout --quiet "$commit"
fi
[ "$(git -C "$out/esp-hosted" rev-parse HEAD)" = "$commit" ] || { echo "build.sh: out/esp-hosted is not at $commit" >&2; exit 1; }
[ -z "$(git -C "$out/esp-hosted" status --porcelain)" ] || { echo "build.sh: out/esp-hosted has changes: remove it" >&2; exit 1; }
fi

# The work tree: FG's whole esp_hosted_fg (its slave reaches ../../../../common), patched in a copy.
rm -rf "$out/work"
mkdir -p "$out/work"
cp -R "$tree/esp_hosted_fg" "$out/work/"
app=$out/work/esp_hosted_fg/esp/esp_driver/network_adapter
(cd "$out/work/esp_hosted_fg" && patch -p1 --quiet --forward < "$here/app-main.patch")
mkdir -p "$app/components"
cp -R "$here/components/coffee" "$app/components/"
cp "$here/partitions.csv" "$here/coffee.defaults" "$app/"
defaults="sdkconfig.defaults;sdkconfig.defaults.esp32;coffee.defaults"
if [ $bench_line = yes ]; then
    printf 'CONFIG_ESP_CONSOLE_NONE=y\n# CONFIG_ESP_CONSOLE_UART_DEFAULT is not set\n' > "$app/bench-line.defaults"
    defaults="$defaults;bench-line.defaults"
fi

bench_env=
[ $bench_line = yes ] && bench_env="-e COFFEE_LINE_BENCH=1"
# shellcheck disable=SC2086
timeout 1200 docker run --rm $bench_env -e DEFAULTS="$defaults" -v "$out/work":/w -w /w/esp_hosted_fg/esp/esp_driver/network_adapter "$image" \
    sh -c 'idf.py -D SDKCONFIG_DEFAULTS="$DEFAULTS" set-target esp32 >/dev/null && idf.py build' \
    > "$out/build.log" 2>&1 || { tail -40 "$out/build.log" >&2; echo "build.sh: the build failed, see $out/build.log" >&2; exit 1; }

bin=$app/build/network_adapter.bin
size=$(wc -c < "$bin" | tr -d ' ')
# The image header's flash bytes: DIO (02), then 4 MB and 40 MHz (20), as the module's own app has them [live].
header=$(od -An -tx1 -j2 -N2 "$bin" | tr -d ' \n')
[ "$header" = "0220" ] || { echo "build.sh: the app's flash bytes are $header, not 0220 (DIO, 40 MHz, 4 MB)" >&2; exit 1; }
[ "$size" -le $((0x200000)) ] || { echo "build.sh: the app is $size bytes, more than the factory partition" >&2; exit 1; }
grep -q '^CONFIG_BTDM_CTRL_MODE_BLE_ONLY=y' "$app/sdkconfig" && grep -q '^CONFIG_ESP_WIFI_ENABLED=y\|^CONFIG_ESP32_WIFI_ENABLED=y' "$app/sdkconfig" \
    || { echo "build.sh: the build is not BLE with Wi-Fi" >&2; exit 1; }
if [ $bench_line = yes ]; then
    rm -rf "$out/bench-line"; mkdir -p "$out/bench-line"
    cp "$bin" "$out/bench-line/coffee-radio-bench-line.bin"
    cp "$app/build/bootloader/bootloader.bin" "$app/build/partition_table/partition-table.bin" "$out/bench-line/"
    echo "bench-line/coffee-radio-bench-line.bin  $size bytes: for a bench board only"
    exit 0
fi
cp "$bin" "$out/coffee-radio.bin"
mkdir -p "$out/bench"
cp "$app/build/bootloader/bootloader.bin" "$app/build/partition_table/partition-table.bin" "$out/bench/"
echo "coffee-radio.bin  $size bytes, MD5 $(md5 -q "$out/coffee-radio.bin" 2>/dev/null || md5sum "$out/coffee-radio.bin" | cut -d' ' -f1)"
