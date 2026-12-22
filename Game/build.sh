#!/bin/bash
# build.sh GAME : builds the game for Linux from your own copy: a disc image (.iso) or a folder with default.xex.
# Needs podman or docker, and python3 for a disc image.
set -eu
game=$(realpath "$1"); cd "$(dirname "$(realpath "$0")")"
engine=$(command -v podman || command -v docker)
mkdir -p assets out
if [ -d "$game" ]; then cp "$game/default.xex" assets/; else python3 -I xex_from_iso.py "$game" assets/default.xex; fi
if ! echo "a7008a47c69d56207bc07665ec862fc1a5d29f78b882a23b8c495dc6a0571c78  assets/default.xex" | sha256sum -c --status; then
    echo "This is another edition than the one this was made for (USA, first release, media ID 04AE7616)." >&2; exit 1
fi
if [ ! -d sdk/linux-amd64 ]; then
    curl -fLo sdk.zip https://github.com/rexglue/rexglue-sdk/releases/download/v0.15.0/rexglue-sdk-0.15.0-linux-amd64.zip
    echo "d017bc343f212b590623a155c4aceec1e26a05d34e4f8667ae23f47c40425fc9  sdk.zip" | sha256sum -c
    unzip -q sdk.zip -d sdk; rm sdk.zip
fi
"$engine" build -t rb2-build - < Containerfile
"$engine" run --rm --security-opt label=disable -v "$PWD/..:/rb2" -w /rb2/Game rb2-build bash -c "
    sdk/linux-amd64/bin/rexglue codegen &&
    cmake -S . -B out -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-20 -DCMAKE_CXX_COMPILER=clang++-20 -DCMAKE_PREFIX_PATH=/rb2/Game/sdk/linux-amd64 &&
    ninja -C out -j${JOBS:-$(nproc)}"
[ -e out/rb2.toml ] || printf '[title]\ngame_root = "%s"\n\n[hid]\nmnk_mode = true\n' "$(sed 's/[\\"]/\\&/g' <<< "$game")" > out/rb2.toml
echo "Done. Start it with: $PWD/out/rb2"
