#!/bin/bash
# pack.sh linux|windows LLVM OUT : makes the folder OUT/compiler, with which the launcher builds the game's code on the player's
# computer. LLVM is an unpacked official release of LLVM 20 for that system. Run it after build.sh, which gets the SDK.
set -eu
system=$1; llvm=$(realpath "$2"); out=$(realpath "$3")/compiler; cd "$(dirname "$(realpath "$0")")"
rm -rf "$out"; mkdir -p "$out"/{bin,lib/clang/20,include/rex/ppc}
if [ "$system" = windows ]; then
    sdk=sdk/win-amd64
    cp "$llvm/bin/clang.exe" "$llvm/bin/lld.exe" $sdk/bin/rexglue.exe "$out/bin/"
    cp $sdk/lib/{rexkernel,rexxam,rexxbdm,rexppc,rexbase}.lib "$out/lib/"
    "${DLLTOOL:-llvm-dlltool}" -m i386:x86-64 -d gamecode/ucrt.def -l "$out/lib/ucrt.lib"
else
    sdk=sdk/linux-amd64
    cp -L "$llvm/bin/clang-20" "$out/bin/clang"; cp -L "$llvm/bin/lld" $sdk/bin/rexglue "$out/bin/"
    strip "$out/bin/clang" "$out/bin/lld"
    # lld asks for libxml2.so.2, which new systems no longer have. It uses it only for the manifests of Windows programs, so empty functions do.
    stub=$(mktemp -d); objdump -T "$out/bin/lld" | sed -n 's/.*(\(LIBXML2_[0-9.]*\)) \(xml.*\)/\1 \2/p' > "$stub/names"
    while read -r _ name; do echo "void $name(void) { __builtin_trap(); }"; done < "$stub/names" > "$stub/xml.c"
    cut -d' ' -f1 "$stub/names" | sort -u | while read -r v; do echo "$v { global:$(sed -n "s/^$v \(.*\)/ \1;/p" "$stub/names" | tr -d '\n') };"; done > "$stub/versions"
    cc -shared -nostdlib -fPIC -Wl,-soname,libxml2.so.2,--version-script="$stub/versions" -o "$out/bin/libxml2.so.2" "$stub/xml.c"; rm -r "$stub"
fi
cp -r "$llvm/lib/clang/20/include" "$out/lib/clang/20/"
for h in types platform ppc/context ppc/fpu ppc/vmx ppc/mmio ppc/recompiled_code; do cp $sdk/include/rex/$h.h "$out/include/rex/$h.h"; done
cp -r $sdk/include/simde "$out/include/"
mkdir "$out/src"; cp src/game_code.h "$out/src/"
mkdir "$out/gamecode"; cp -r gamecode/include gamecode/game_code.cpp gamecode/hooks.inc "$out/gamecode/"
cp gamecode/flags.txt rb2_manifest.toml "$out/"
# The launcher builds again when this changes.
(cd "$out" && find . -type f ! -name version -print0 | sort -z | xargs -0 sha256sum | sha256sum | cut -c1-16) > "$out/version.new"; mv "$out/version.new" "$out/version"
du -sh "$out"
