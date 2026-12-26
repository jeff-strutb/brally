#!/bin/sh
# tools/toolchains/android/setup.sh: SDL 3 for the Android builds
# (ports/brally/tools/androidcc.sh): static, for each processor, only the parts
# the Android host uses (the activity, keys, game controllers, sound).
# Its source is the Linux builds' (tools/toolchains/linux/setup.sh); its Java
# side is compiled with the package (ports/remastered/android/package.sh).
#
#   sdl3-arm64-v8a/, sdl3-x86_64/   include, lib
#   sdl3-java/                      org/libsdl/app
#
#   setup.sh [arm64-v8a] [x86_64]   (none named: both)
#   env: ANDROID_HOME, ANDROID_NDK_HOME (androidcc.sh)
set -e
cd "$(dirname "$0")"
A=$(pwd)
R=$(cd ../../.. && pwd)
SRC=$R/tools/toolchains/linux/sdl3-src
[ $# -gt 0 ] || set -- arm64-v8a x86_64
[ -f "$SRC/CMakeLists.txt" ] || { echo "setup: no source of SDL 3 at $SRC (tools/toolchains/linux/setup.sh)" >&2; exit 1; }
CLANG=$("$R/ports/brally/tools/androidcc.sh" -print-prog-name=clang)
NDK=${CLANG%/toolchains/llvm/*}
[ -f "$NDK/build/cmake/android.toolchain.cmake" ] || { echo "setup: no NDK at $NDK" >&2; exit 1; }
for ABI in "$@"; do
    case $ABI in arm64-v8a|x86_64) ;; *) echo "setup: arm64-v8a or x86_64 (got $ABI)" >&2; exit 2;; esac
    [ ! -f sdl3-$ABI/lib/libSDL3.a ] || continue
    W=$A/sdl3-build-$ABI
    rm -rf "$W" && mkdir -p "$W"
    # (its messages name its source files: not with the folders of this machine)
    cmake -S "$SRC" -B "$W" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI=$ABI -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_static \
        -DCMAKE_C_FLAGS="-ffile-prefix-map=$SRC=sdl3 -ffile-prefix-map=$W=sdl3" \
        -DCMAKE_CXX_FLAGS="-ffile-prefix-map=$SRC=sdl3 -ffile-prefix-map=$W=sdl3" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$A/sdl3-$ABI" -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF \
        -DSDL_ANDROID_JAR=OFF -DSDL_HIDAPI=OFF -DSDL_CAMERA=OFF -DSDL_GPU=OFF -DSDL_RENDER=OFF \
        -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF -DSDL_VULKAN=OFF -DSDL_SENSOR=OFF -DSDL_POWER=OFF \
        -DSDL_DIALOG=OFF -DSDL_TRAY=OFF > "$W/cmake.log"
    ninja -C "$W" > "$W/build.log" || { tail -20 "$W/build.log" >&2; exit 1; }
    cmake --install "$W" > /dev/null
    rm -rf "$W"
    echo "[ok] SDL 3 (static, Android $ABI)"
done
if [ ! -d sdl3-java/org ]; then
    mkdir -p sdl3-java
    cp -R "$SRC/android-project/app/src/main/java/org" sdl3-java/
fi
