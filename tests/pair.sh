#!/bin/bash
# SPDX-License-Identifier: MIT
set -eo pipefail
cd "$(dirname "$0")/.."
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
flags=(-Wall -Wextra -Werror -O2 -Imain -Ivendor)
if [ "${SANITIZE:-0}" = 1 ]; then
    flags+=(-g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all)
fi
cc -std=c11 "${flags[@]}" -c vendor/qrcodegen.c -o "$tmp/qr.o"
c++ -std=c++17 "${flags[@]}" tests/pair.cpp main/Pair.cpp "$tmp/qr.o" -o "$tmp/pair"
"$tmp/pair" "$@"
