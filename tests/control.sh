#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d ./.control.XXXXXXXX)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
set -- -Wall -Wextra -Werror -O2 -I../vendor -I../main -DCJSON_NESTING_LIMIT=4
if [ "${SANITIZE:-0}" = 1 ]; then
    set -- "$@" -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all
fi
"${CC:-cc}" "$@" -std=c99 -Wno-deprecated-declarations -c ../vendor/cJSON.c -o "$tmp/json.o"
"${CXX:-c++}" "$@" -std=c++17 control.cpp ../main/Control.cpp "$tmp/json.o" -o "$tmp/control"
"$tmp/control"
