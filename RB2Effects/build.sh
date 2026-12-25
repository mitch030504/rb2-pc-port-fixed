#!/bin/bash
# build.sh linux|windows OUT : makes the library that plays .xv2pack files and puts it into the folder OUT, beside the game. Needs the .NET 9 SDK, and
# clang for Linux. For Windows it needs lld and MSVC_ROOT (see docs/SOURCE.md).
set -eu
system=$1; out=$(realpath "$2"); here=$(dirname "$(realpath "$0")"); work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
cp -r "$here/Library" "$here/Xv2Pack" "$work"
publish() { dotnet publish "$work/Library" -c Release -o "$work/made" --nologo -v q "$@"; }
if [ "$system" = linux ]; then
    publish -r linux-x64; cp "$work/made/RB2Effects.so" "$out/libRB2Effects.so"
else
    # pdbaltpath: otherwise the path of the .pdb on this computer is in the library
    printf '#!/bin/sh\nexec lld-link "/winsysroot:%s" "$@" /pdbaltpath:RB2Effects.pdb\n' "$(realpath "$MSVC_ROOT")" > "$work/link"; chmod +x "$work/link"
    publish -r win-x64 -p:DisableUnsupportedError=true -p:IlcUseEnvironmentalTools=true -p:CppLinker="$work/link"; cp "$work/made/RB2Effects.dll" "$out/"
fi
