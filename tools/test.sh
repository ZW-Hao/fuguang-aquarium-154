#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -eo pipefail
cd "$(dirname "$0")/.."
export PYTHONDONTWRITEBYTECODE=1
case "$1" in ''|--built) ;; *) echo "Usage: bash tools/test.sh [--built]" >&2; exit 2;; esac
python3 tools/check_assets.py
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
flags=(-std=c++17 -Wall -Wextra -Werror -O2 -Isrc -DBLUE_TEST)
if [ "${SANITIZE:-0}" = 1 ]; then
    flags+=(-g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all)
fi
libs=()
if [ "$(uname -s)" != Darwin ]; then libs+=(-lcrypto); fi
"${CXX:-c++}" "${flags[@]}" -DBLUE_SKU=33866 tests/regression.cpp src/Blue.cpp "${libs[@]}" -o "$tmp/test"
image=()
if [ "$1" = --built ]; then
    python3 tools/verify.py 33866 build-33866
    image+=(build-33866/blue-33866-0x0.bin)
fi
"$tmp/test" assets/33866.fgs "${image[@]}"
