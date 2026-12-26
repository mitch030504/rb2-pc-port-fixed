#!/bin/bash
# release.sh LLVM_LINUX LLVM_WINDOWS OUT : makes the downloads for Linux and Windows in the folder OUT. No game is needed and none is in them:
# the launcher builds the game's code on the player's computer. LLVM_* are unpacked official releases of LLVM 20.1.8.
# Needs podman or docker, the .NET 9 SDK, clang and lld, zip, and MSVC_ROOT (see docs/SOURCE.md). The version is that of the launcher.
set -eu
llvm_linux=$(realpath "$1"); llvm_windows=$(realpath "$2"); mkdir -p "$3"; out=$(realpath "$3"); msvc=$(realpath "$MSVC_ROOT")
cd "$(dirname "$(realpath "$0")")"
version=$(sed -n 's/.*AssemblyVersion("\([0-9]*\.[0-9]*\.[0-9]*\).*/\1/p' ../Launcher/Properties/AssemblyInfo.cs)
MSVC_ROOT='' ./build.sh
MSVC_ROOT=$msvc ./build.sh
for system in linux windows; do
    name=rb2-pc-port-$version-$system-x64; folder=$out/$name; rm -rf "$folder"; mkdir -p "$folder"/{Modloader/Characters,licenses}
    if [ $system = linux ]; then
        rid=linux-x64; llvm=$llvm_linux; sdk=sdk/linux-amd64; cp out/rb2 out/lib*.so* "$folder/"; rm -f "$folder/librb2_game.so"
    else
        rid=win-x64; llvm=$llvm_windows; sdk=sdk/win-amd64; cp out-windows/rb2.exe out-windows/*.dll "$folder/"; rm -f "$folder/rb2_game.dll"
    fi
    for project in Launcher ModManager; do dotnet publish ../$project -c Release -r $rid --self-contained -p:DebugType=none -v quiet -nologo -clp:ErrorsOnly -o "$folder"; done
    ../RB2Effects/build.sh $system "$folder"
    [ $system = windows ] || "$folder/Raging Blast 2 Launcher" --self-test
    find "$folder" -name "*.pdb" -delete
    ./pack.sh $system "$llvm" "$folder"
    cp ../README.md ../recomplauncher.json "$folder/"
    cp -r $sdk/licenses/. "$folder/licenses/"; cp graphics/fsr/LICENSE.txt "$folder/licenses/FSR.txt"
    curl -fsSLo "$folder/licenses/LLVM.txt" https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-20.1.8/llvm/LICENSE.TXT
    curl -fsSLo "$folder/licenses/dotnet.txt" https://raw.githubusercontent.com/dotnet/runtime/v9.0.0/THIRD-PARTY-NOTICES.TXT
    curl -fsSLo "$folder/licenses/Avalonia.txt" https://raw.githubusercontent.com/AvaloniaUI/Avalonia/master/licence.md
    # The game's code must never be in a download.
    if find "$folder" -iname '*rb2_game*' -o -iname '*.xex' -o -iname 'rb2_recomp*' -o -iname '*.afs' -o -iname '*.iso' -o -name artwork | grep .; then echo "Game files in $folder" >&2; exit 1; fi
    if grep -rlF "$HOME/" "$folder"; then echo "A path of this computer in $folder" >&2; exit 1; fi
    if [ $system = linux ]; then tar -C "$out" --owner=0 --group=0 --numeric-owner -czf "$out/$name.tar.gz" "$name"; else (cd "$out" && rm -f "$name.zip" && zip -qr9 "$name.zip" "$name"); fi
done
(cd "$out" && sha256sum rb2-pc-port-$version-*.{tar.gz,zip} | tee SHA256SUMS && ls -la rb2-pc-port-$version-*.{tar.gz,zip})
