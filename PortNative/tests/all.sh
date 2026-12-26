#!/bin/bash
# all.sh [BUILD_FOLDER]: builds the programs of this folder and runs their checks. Needs clang++ or CXX, zlib, openssl and Python.
set -eo pipefail
cd "$(dirname "$0")/.."
out=${1:-$(mktemp -d)}; mkdir -p "$out"
export out CXX="${CXX:-clang++}"
build() { [ "$out/$1.o" -nt "$1.cpp" ] && [ -z "$(find . ../Game/src -name '*.h' -newer "$out/$1.o" -print -quit)" ] || "$CXX" -std=c++23 -O2 -c "$1.cpp" -o "$out/$1.o"; }
export -f build
ls *.cpp | sed 's/\.cpp$//' | xargs -P"$(nproc)" -I{} bash -c 'build {}'
rm -f "$out/parts.a"; ar rcs "$out/parts.a" $(ls *.cpp | grep -v '^check_\|_main' | sed "s|\(.*\)\.cpp|$out/\1.o|")
for program in check_* install_main scan_main; do program=${program%.cpp}; "$CXX" "$out/$program.o" "$out/parts.a" -lz -o "$out/$program"; done
status=0
run() { echo "== $1"; "${@:2}" || status=1; }
run "installer" python3 tests/check.py "$out/install_main"
run "protected files" python3 tests/check_protected.py "$out/install_main"
run "mod.toml and character.json" python3 tests/check_mod_files.py "$out/check_mod_file"
run "folders" python3 tests/check_scan.py "$out/scan_main" "$out/install_main"
run "PS3 files" python3 tests/check_ps3.py "$out/scan_main"
run "archives" python3 tests/check_archive.py "$out/check_archive"
run "added characters" python3 tests/check_added.py "$out/check_added"
run "more than 27 added forms" "$out/check_seats"
run "stages from the PS3 game" python3 tests/check_stages.py "$out/check_stages"
run "models from other games" python3 tests/check_models.py "$out/check_models"
run "models from Xenoverse 2" python3 tests/check_xv2_models.py "$out/check_models"
run "models from Sparking! ZERO and others" python3 tests/check_more_models.py "$out/check_models"
run "effects from Xenoverse 2" "$out/check_effect_packs"
run "effects from Sparking! ZERO" "$out/check_sz_effects"
run "effects of this port's original" "$out/check_own_effects"
run "controllers" "$out/check_pad"
run "120 FPS" "$out/check_fps120"
run "partners of a saved replay" "$out/check_tag_replay"
run "online play" "$out/check_online"
exit $status
