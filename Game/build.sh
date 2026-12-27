#!/bin/bash
# build.sh GAME : builds the game for Linux from your own copy: a disc image (.iso) or a folder with default.xex.
# Without GAME it builds only the program, which has nothing of the game in it. Needs podman or docker, and python3 for a disc image.
# MSVC_ROOT=FOLDER build.sh GAME : builds it for Windows instead, see docs/SOURCE.md.
set -eu
game=${1:+$(realpath "$1")}; msvc=${MSVC_ROOT:+$(realpath "$MSVC_ROOT")}; cd "$(dirname "$(realpath "$0")")"
engine=$(command -v podman || command -v docker)
mkdir -p assets
if [ -z "$game" ]; then :
elif [ -d "$game" ]; then cp "$game/default.xex" assets/; else python3 -I xex_from_iso.py "$game" assets/default.xex; fi
if [ -n "$game" ] && ! echo "a7008a47c69d56207bc07665ec862fc1a5d29f78b882a23b8c495dc6a0571c78  assets/default.xex" | sha256sum -c --status; then
    echo "This is another edition than the one this was made for (USA, first release, media ID 04AE7616)." >&2; exit 1
fi
sdk() {
    [ -d "sdk/$1" ] && return
    curl -fLo sdk.zip "https://github.com/rexglue/rexglue-sdk/releases/download/v0.15.0/rexglue-sdk-0.15.0-$1.zip"
    echo "$2  sdk.zip" | sha256sum -c
    unzip -q sdk.zip -d sdk; rm sdk.zip
}
sdk linux-amd64 d017bc343f212b590623a155c4aceec1e26a05d34e4f8667ae23f47c40425fc9
if [ -n "$msvc" ]; then
    sdk win-amd64 4e0677a3057a93f0f83dfd71ca0a084daa671329bef5b97e3e9d013215d277c0
    system=windows; out=out-windows; mount=(-v "$msvc:/msvc:ro")
    options="-DCMAKE_TOOLCHAIN_FILE=windows.cmake -DMSVC_ROOT=/msvc -DCMAKE_PREFIX_PATH=/rb2/Game/sdk/win-amd64"
else
    system=linux; out=out; mount=()
    options="-DCMAKE_C_COMPILER=clang-20 -DCMAKE_CXX_COMPILER=clang++-20 -DCMAKE_PREFIX_PATH=/rb2/Game/sdk/linux-amd64"
fi
"$engine" build -t rb2-build - < Containerfile
ENGINE=$engine MSVC_ROOT=$msvc graphics/build.sh $system
# As the owner of this folder: with Docker everything would belong to root otherwise. (With Podman that owner is root in the container.)
"$engine" run --rm --security-opt label=disable -v "$PWD/..:/rb2" "${mount[@]}" -w /rb2/Game rb2-build bash -c 'exec setpriv --reuid "$(stat -c %u /rb2)" --regid "$(stat -c %g /rb2)" --clear-groups bash -c "$0"' "
    ${game:+sdk/linux-amd64/bin/rexglue codegen &&}
    cmake -S . -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release $options &&
    ninja -C $out -j${JOBS:-$(nproc)} ${game:+&& JOBS=${JOBS:-$(nproc)} gamecode/build.sh $system $out}"
if [ -z "$game" ]; then echo "Done, without the game: $PWD/$out"; exit; fi
if [ $out = out-windows ]; then echo "Done: $PWD/$out/rb2.exe. Choose the disc image in the launcher, or write it into rb2.toml."; exit; fi
[ -e out/rb2.toml ] || printf '[title]\ngame_root = "%s"\n\n[hid]\nmnk_mode = true\n' "$(sed 's/[\\"]/\\&/g' <<< "$game")" > out/rb2.toml
echo "Done. Start it with: $PWD/out/rb2"
