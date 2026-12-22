#!/bin/bash
# build.sh linux|windows OUT : builds the library with the game's translated code into the folder OUT. Run in Game/, after
# rexglue codegen. Needs only clang 20, lld and the SDK: no headers or libraries of the system.
set -eu
out=$2; objects=$out/gamecode
if [ "$1" = windows ]; then sdk=sdk/win-amd64; library=$out/rb2_game.dll; target=(--target=x86_64-pc-windows-msvc)
else sdk=sdk/linux-amd64; library=$out/librb2_game.so; target=(-fPIC -fasynchronous-unwind-tables); fi
if [ -e "$library" ] && [ -z "$(find gamecode src/game_code.h generated/default -newer "$library" -type f ! -name 'codegen.*' -print -quit)" ]; then exit; fi

rm -rf "$objects"; mkdir -p "$objects"
flags=("${target[@]}" -std=c++23 -O3 -msse4.1 -g0 -w -DNDEBUG -DREX_PHYSICAL_OFFSET_IN_CODE=0 -fno-exceptions -fno-math-errno -fno-threadsafe-statics
       -nostdinc++ -nostdlibinc -Igamecode/include -isystem "$sdk/include" -Igenerated/default)
printf '%s\0' gamecode/game_code.cpp generated/default/rb2_init.cpp generated/default/rb2_recomp.*.cpp |
    xargs -0 -P "${JOBS:-$(nproc)}" -I{} bash -c 'clang++-20 "${@:3}" -c "$1" -o "$2/$(basename "$1").o"' _ {} "$objects" "${flags[@]}"
if [ "$1" = windows ]; then
    llvm-dlltool-20 -m i386:x86-64 -d gamecode/ucrt.def -l "$objects/ucrt.lib"
    lld-link-20 /dll /nodefaultlib /noentry /opt:ref "/out:$library" "$objects"/*.o "$objects/ucrt.lib" $sdk/lib/{rexkernel,rexxam,rexxbdm,rexppc,rexbase}.lib
else
    clang++-20 -shared -nostdlib -fuse-ld=lld -Wl,-Bsymbolic,-z,now -o "$library" "$objects"/*.o -L$sdk/lib -lrexkernel -lrexxam -lrexxbdm -lrexppc -lrexbase
fi
rm -r "$objects"
