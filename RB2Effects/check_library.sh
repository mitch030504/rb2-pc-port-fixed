#!/bin/bash
# Builds the library for Linux and calls it from C++ with the same program that compare.sh uses on the original. What it
# draws and reports must equal the output of Xv2Pack, which compare.sh checks against the original. Needs dotnet, clang and g++.
set -eu
here=$(cd "$(dirname "$0")" && pwd); work=$(mktemp -d)
cp -r "$here/Library" "$here/Xv2Pack" "$work"
dotnet build "$work/Xv2Pack" -c Release -o "$work/tool" --nologo -v q
dotnet publish "$work/Library" -c Release -r linux-x64 -o "$work/library" --nologo -v q
g++ -std=c++20 -I"$here" "$here/compare_with_dll.cpp" -o "$work/call" -ldl
export DOTNET_EnableAVX2=0
dotnet "$work/tool/Xv2Pack.dll" --make-tests "$work/files"
cd "$work/files"
packs=(); for f in *.xv2pack; do [[ $f == play_* ]] || packs+=("$f"); done # play_ looks into the memory of the original
dotnet "$work/tool/Xv2Pack.dll" "${packs[@]}" > "$work/mine"
"$work/call" "$work/library/RB2Effects.so" "${packs[@]}" > "$work/library.txt"
for side in mine library.txt; do sed -Ei 's/: rejected.*/: rejected/; s/ +$//; s/-0\.000/0.000/g; s/-?NaN/nan/Ig' "$work/$side"; done
cmp "$work/mine" "$work/library.txt" # stops here when they differ, and the folder stays
echo "All ${#packs[@]} packs match, $(wc -l < "$work/mine") lines."
rm -rf "$work"
