#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -eo pipefail
cd "$(dirname "$0")/.."
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
flags=(-std=c++17 -Wall -Wextra -Werror -O2 -Isrc -DBLUE_SKU=33866)
if [ "${SANITIZE:-0}" = 1 ]; then
    flags+=(-g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all)
fi
libs=()
if [ "$(uname -s)" != Darwin ]; then libs+=(-lcrypto); fi
"${CXX:-c++}" "${flags[@]}" tests/tint.cpp src/Blue.cpp "${libs[@]}" -o "$tmp/tint"
"$tmp/tint" assets/33866.fgs
