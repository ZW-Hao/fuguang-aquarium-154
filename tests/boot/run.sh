#!/bin/sh
# SPDX-License-Identifier: MIT
# Compile the actual app entry point against the display mock, never a device.
set -eu
cd "$(dirname "$0")"
case "${1:-}" in ''|--built) ;; *) echo "Usage: sh tests/boot/run.sh [--built]" >&2; exit 2;; esac
tmp=$(mktemp -d "${TMPDIR:-/tmp}/blue-boot.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
mkdir "$tmp/driver" "$tmp/freertos"
for header in freertos/FreeRTOS freertos/semphr freertos/task driver/gpio driver/spi_master \
              esp_attr esp_lcd_io_spi \
              esp_lcd_panel_st7789 esp_lcd_panel_ops esp_heap_caps esp_log esp_partition \
              esp_random esp_timer; do
    : > "$tmp/$header.h"
done
mode="${1:-}"
set -- -std=c++17 -Wall -Wextra -Werror -O2 -I"$tmp" -I../../src
if [ "${SANITIZE:-0}" = 1 ]; then
    set -- "$@" -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all
fi
if [ "$(uname -s)" != Darwin ]; then lib=-lcrypto; else lib=; fi
poses="../../assets/33866.fgs"
size=$(wc -c < "$poses" | tr -d ' ')
"${CXX:-c++}" "$@" -DBLUE_SKU=33866 -DBLUE_BYTES="$size" \
   boot.cpp ../../src/Blue.cpp $lib -o "$tmp/boot"
if [ "$mode" = --built ]; then
    python3 -B ../../tools/verify.py 33866 ../../build-33866
    image="../../build-33866/blue-33866-0x0.bin"
else
    image="$poses"
fi
# A new process for each boot also resets every static driver variable.
for test in cold live saved seed-zero wrap missing move writable short memory corrupt read-error incompatible; do
    "$tmp/boot" "$test" "$image" "$poses"
done
echo "PASS 33866 rejected missing/misplaced/writable/short bank, failed PSRAM, damaged pose, read fault and incompatible bank before light"
