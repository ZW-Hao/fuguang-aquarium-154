#!/bin/sh
# SPDX-License-Identifier: MIT
# Compile the ST7789 driver against host-only bus and DMA stubs.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/blue-panel.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
mkdir "$tmp/driver" "$tmp/freertos"
for header in freertos/FreeRTOS freertos/semphr driver/gpio driver/spi_master \
              esp_attr esp_lcd_io_spi \
              esp_lcd_panel_st7789 esp_lcd_panel_ops; do
    : > "$tmp/$header.h"
done
set -- -std=c++17 -Wall -Wextra -Werror -O2 -I"$tmp"
if [ "${SANITIZE:-0}" = 1 ]; then
    set -- "$@" -g -fsanitize=address,undefined -fno-sanitize-recover=all
fi
"${CXX:-c++}" "$@" panel_test.cpp -o "$tmp/panel"
"$tmp/panel"
