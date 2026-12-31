#!/bin/bash
# SPDX-License-Identifier: MIT
# Optional macOS-only independent image decode. Does not open any network.
set -eo pipefail
cd "$(dirname "$0")/.."
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
bash tests/pair.sh "$tmp/ap.ppm" "$tmp/lan.ppm" "$tmp/new.ppm"
for name in ap lan new;do
    sips -s format png "$tmp/$name.ppm" --out "$tmp/$name.png" >/dev/null
done
clang -fobjc-arc -framework Foundation -framework CoreImage tests/qr_scan.m -o "$tmp/check"
"$tmp/check" "$tmp/ap.png" "$tmp/lan.png" "$tmp/new.png"
