#!/usr/bin/env bash
# Network transport self-test: one IPureServer + clients over real ENet sockets on localhost.
# No game data or GPU needed. Build the engine first (bin/<arch>/Release must exist).
# Usage (from the repo root, inside `nix develop`):  tools/nettest/run.sh
set -euo pipefail
S=$(cd "$(dirname "$0")/../.." && pwd)
LIB=$(ls -d "$S"/bin/*/Release* "$S"/bin/*/* 2>/dev/null | head -1)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
cp "$S/tools/nettest/fsgame.ltx" "$W/"; mkdir -p "$W/_appdata_/logs"
g++ -std=gnu++17 -O1 -g -DNDEBUG -DXRAY_EXCEPTIONS=1 -I"$S/src" -I"$S/src/xrNetServer" \
    -I"$S/Externals/enet/include" -I"$S/Externals/tracy/public" $(pkg-config --cflags sdl2) \
    -include "$S/src/xrNetServer/stdafx.h" "$S/tools/nettest/nettest.cpp" -o "$W/nettest" \
    -L"$LIB" -l:xrNetServer.so -l:xrCore.so -Wl,-rpath,"$LIB" -lpthread
cd "$W" && ./nettest | grep -E "^(ok|FAIL)|PASSED|FAILED"
