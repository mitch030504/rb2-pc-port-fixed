#!/bin/bash
# graphics/build.sh linux|windows : builds the SDK's graphics library with clears.patch and fsr/fsr.patch and puts it into ../sdk. ../build.sh runs it, with ENGINE
# and MSVC_ROOT set, after it made the container image rb2-build.
set -eu
system=$1; cd "$(dirname "$(realpath "$0")")"
done=../sdk/graphics-$system; now=$(cat clears.patch fsr/fsr.patch build.sh Containerfile | sha256sum)
[ "$(cat "$done" 2>/dev/null)" != "$now" ] || exit 0
if [ $system = windows ]; then
    target=rexgpu-xenos-d3d12; file=win-amd64/$target.dll; to=../sdk/win-amd64/bin; mount=(-v "$MSVC_ROOT:/msvc:ro")
    flags="-Xmicrosoft-windows-sys-root /msvc -idirafter /names"; options="-DCMAKE_TOOLCHAIN_FILE=/names/windows.cmake -DMSVC_ROOT=/msvc"
else
    target=rexgpu-xenos-vulkan; file=linux-amd64/lib$target.so; to=../sdk/linux-amd64/lib; mount=()
    flags=; options="-DCMAKE_C_COMPILER=clang-20 -DCMAKE_CXX_COMPILER=clang++-20"
fi
"$ENGINE" build -t rb2-graphics - < Containerfile
"$ENGINE" run --rm --security-opt label=disable -v "$PWD/..:/game" "${mount[@]}" rb2-graphics bash -euc "
    git -c advice.detachedHead=false clone -q --depth 1 -b v0.15.0 --recurse-submodules --shallow-submodules https://github.com/rexglue/rexglue-sdk.git /src
    cd /src; [ \$(git rev-parse HEAD) = 0a5135fadf3befbf7782a7417cef68c730c5b443 ]; git apply /game/graphics/clears.patch /game/graphics/fsr/fsr.patch
    # The SDK asks for a newer clang on Windows than the game does, and writes the names of two headers as Windows does not mind them.
    mkdir /names; sed 's/-20)/-22)/' /game/windows.cmake > /names/windows.cmake
    echo '#include <objbase.h>' > /names/ObjBase.h; echo '#include <sdkddkver.h>' > /names/SDKDDKVer.h
    cmake -S . -B /out -G Ninja -DCMAKE_BUILD_TYPE=Release $options -DCMAKE_C_FLAGS='$flags -march=x86-64-v2' -DCMAKE_CXX_FLAGS='$flags -march=x86-64-v2' \
        -DCMAKE_CXX_STANDARD=23 -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON -DREXGLUE_BUILD_TESTS=OFF
    cmake --build /out -j ${JOBS:-$(nproc)} --target $target; cp out/$file /game/graphics/; chown --reference=/game /game/graphics/$(basename $file)"
mv "$(basename $file)" $to/; echo "$now" > "$done"
