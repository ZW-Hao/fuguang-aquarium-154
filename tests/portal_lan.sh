#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Compile the board's production request handler, session storage, LAN gate
# and JSON controller in the same translation units as the firmware.
set -eo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 - "$tmp" <<'PY'
from pathlib import Path
import sys
text=Path('main/portal.cpp').read_text()
def part(start, stop):
    begin=text.index(start)
    end=text.index(stop,begin)
    return text[begin:end]
board=part('struct NetworkRecord {', '    bool disconnect()')
storage=part('int loadHue()', 'void startPhone()')
handlers=Path('main/Api.inc').read_text()
assert '#include "LanServer.inc"' in handlers and 'esp_err_t handle(' in handlers
assert 'bool saveHome(' in board and 'bool saveHue(' in board
Path(sys.argv[1],'production.inc').write_text(board+'} board;\n'+storage+handlers+'\n')

PY
opts=(-Wall -Wextra -Werror -O2 -DCJSON_NESTING_LIMIT=4 -Ivendor -Imain -I"$tmp")
if [ "${SANITIZE:-0}" = 1 ]; then
    opts+=(-g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all)
fi
"${CC:-cc}" -std=c99 "${opts[@]}" -Wno-deprecated-declarations -c vendor/cJSON.c -o "$tmp/json.o"
"${CXX:-c++}" -std=c++17 "${opts[@]}" tests/portal_lan.cpp main/Control.cpp "$tmp/json.o" -o "$tmp/check"
"$tmp/check"
