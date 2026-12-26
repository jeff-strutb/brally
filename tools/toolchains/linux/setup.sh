#!/bin/sh
# tools/toolchains/linux/setup.sh: the Linux build environment the ports'
# Linux builds use (ports/brally/tools/linuxcc.sh), x86-64 and 64-bit ARM,
# staged here and nowhere else on the machine but for LLVM's linker and
# binutils (brew install lld llvm).
#
#   sysroot/   Valve's Steam Runtime 3 "sniper" SDK (Debian 11, glibc 2.31):
#              the runtime Steam Deck games build against, with the GTK 3,
#              Wayland, X11, PipeWire and Vulkan headers. Its absolute
#              symbolic links are made relative so they resolve inside it.
#   sdl3/      SDL 3, static and position-independent, every system library
#              (X11, Wayland, ALSA, PulseAudio, PipeWire, udev, D-Bus) loaded
#              at run time, so a game needs none of them to start.
#
#   appimage/runtime-x86_64   the AppImage runtime (type2-runtime, pinned): the
#              Linux Rally Builder is it with a squashfs of the builder after it
#              (builder/build.sh; mksquashfs: brew install squashfs)
#
# and for 64-bit ARM:
#
#   sysroot-arm64/   Ubuntu 22.04's C library, libstdc++, X11, PulseAudio,
#              PipeWire and Vulkan for arm64 (glibc 2.35: Valve has no ARM SDK of
#              sniper's age). Not downloaded: a link to LINUX_SYSROOT_ARM64, by
#              default ~/jammy-sysroot-arm64
#   headers-arm64/   ALSA's, udev's and Vulkan's headers, the same on every
#              processor, from the Steam Runtime (Ubuntu's are not there, or older)
#   sdl3-arm64/      SDL 3 as above
#   appimage/runtime-aarch64   the AppImage runtime
#
#   setup.sh [x86_64] [arm64]   (none named: x86_64)
#
# Downloads (once, kept in dl/): the SDK, 1.23 GB, SDL's source, 16 MB, and the
# AppImage runtimes, 1 MB each.
set -e
DO_X64=1 DO_ARM=
if [ $# -gt 0 ]; then
    DO_X64=
    for a in "$@"; do
        case $a in x86_64) DO_X64=1;; arm64) DO_ARM=1;; *) echo "setup: x86_64 or arm64 (got $a)" >&2; exit 2;; esac
    done
fi
cd "$(dirname "$0")"
L=$(pwd)
R=$(cd ../../.. && pwd)
SNIPER=3.0.20261021.266025
SNIPER_URL="https://repo.steampowered.com/steamrt3/images/$SNIPER/com.valvesoftware.SteamRuntime.Sdk-amd64%2Ci386-sniper-sysroot.tar.gz"
SDL=3.4.20
RUNTIME_URL="https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime"
RUNTIME_X64_SHA256="2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d"
RUNTIME_ARM_SHA256="00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444"
SDL_URL="https://github.com/libsdl-org/SDL/releases/download/release-$SDL/SDL3-$SDL.tar.gz"
mkdir -p dl

if [ ! -f sysroot/usr/include/stdio.h ]; then
    [ -f dl/sniper-sdk.tar.gz ] || curl -L --fail -o dl/sniper-sdk.tar.gz "$SNIPER_URL"
    mkdir -p sysroot
    # (FLTK's FL/ and Fl/ collide on a case-insensitive disk; nothing here uses them)
    tar xzf dl/sniper-sdk.tar.gz -C sysroot --exclude './dev/*' --exclude './proc/*' 2>/dev/null || true
    (cd sysroot && find . -type l -lname '/*' | while read -r l; do
        t=$(readlink "$l")
        ln -sfn "$(python3 -c 'import os,sys; print(os.path.relpath("."+sys.argv[1], sys.argv[2]))' "$t" "$(dirname "$l")")" "$l"
    done)
    echo "[ok] sysroot (Steam Runtime sniper $SNIPER)"
fi

sdl_source() {
    [ ! -f sdl3-src/CMakeLists.txt ] || return 0
    [ -f dl/sdl3.tar.gz ] || curl -L --fail -o dl/sdl3.tar.gz "$SDL_URL"
    rm -rf sdl3-src && mkdir -p sdl3-src
    tar xzf dl/sdl3.tar.gz -C sdl3-src --strip-components 1
}

# sdl_build SUFFIX PROCESSOR SYSROOT LIBDIR AR RANLIB [cmake's options...]
sdl_build() {
    suf=$1; proc=$2; sr=$3; lib=$4; ar=$5; ranlib=$6; shift 6
    sdl_source
    rm -rf sdl3-build$suf
    cat > sdl3-toolchain$suf.cmake <<EOF
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR $proc)
set(CMAKE_SYSROOT $sr)
set(CMAKE_C_COMPILER $R/ports/brally/tools/linuxcc.sh)
set(CMAKE_CXX_COMPILER $R/ports/brally/tools/linuxcc.sh)
# (the Mac's own ar indexes Mach-O only)
set(CMAKE_AR $ar)
set(CMAKE_RANLIB $ranlib)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(ENV{PKG_CONFIG_SYSROOT_DIR} $sr)
set(ENV{PKG_CONFIG_LIBDIR} $sr/usr/lib/$lib/pkgconfig:$sr/usr/share/pkgconfig)
EOF
    cmake -S sdl3-src -B sdl3-build$suf -G Ninja -DCMAKE_TOOLCHAIN_FILE=$L/sdl3-toolchain$suf.cmake \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$L/sdl3$suf -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF \
        -DSDL_DEPS_SHARED=ON -DSDL_WAYLAND_LIBDECOR=ON -DSDL_X11=ON -DSDL_WAYLAND=ON -DSDL_KMSDRM=OFF \
        -DSDL_ALSA=ON -DSDL_PULSEAUDIO=ON -DSDL_PIPEWIRE=ON -DSDL_JACK=OFF -DSDL_SNDIO=OFF \
        -DSDL_VULKAN=ON -DSDL_OPENGL=ON -DSDL_OPENGLES=ON -DSDL_HIDAPI=ON -DSDL_HIDAPI_LIBUSB=OFF \
        -DSDL_LIBUDEV=ON -DSDL_DBUS=ON -DSDL_IBUS=OFF -DSDL_RPATH=OFF "$@" >sdl3-cmake$suf.log
    cmake --build sdl3-build$suf >sdl3-build$suf.log
    cmake --install sdl3-build$suf >/dev/null
    echo "[ok] SDL $SDL (static, $proc)"
}

if [ -n "$DO_X64" ] && [ ! -f sdl3/lib/libSDL3.a ]; then
    sdl_build "" x86_64 $L/sysroot x86_64-linux-gnu \
        "$(command -v x86_64-w64-mingw32-ar)" "$(command -v x86_64-w64-mingw32-ranlib)"   # (they read ELF too)
fi

if [ -n "$DO_ARM" ]; then
    if [ ! -f sysroot-arm64/usr/include/stdio.h ]; then
        SRA=${LINUX_SYSROOT_ARM64:-$HOME/jammy-sysroot-arm64}
        [ -f "$SRA/usr/include/stdio.h" ] || { echo "setup: no ARM sysroot at $SRA (Ubuntu 22.04 arm64: set LINUX_SYSROOT_ARM64)" >&2; exit 1; }
        ln -sfn "$SRA" sysroot-arm64
        echo "[ok] ARM sysroot ($SRA)"
    fi
    if [ ! -f sdl3-arm64/lib/libSDL3.a ]; then
        LLVM=$(brew --prefix llvm)/bin
        LA=$L/sysroot-arm64/usr/lib/aarch64-linux-gnu
        mkdir -p headers-arm64
        for h in alsa libudev.h vulkan vk_video; do cp -RL sysroot/usr/include/$h headers-arm64/; done
        LINUX_ARCH=arm64 && export LINUX_ARCH
        sdl_build -arm64 aarch64 $L/sysroot-arm64 aarch64-linux-gnu "$LLVM/llvm-ar" "$LLVM/llvm-ranlib" \
            -DALSA_INCLUDE_DIR=$L/headers-arm64 -DALSA_LIBRARY=$LA/libasound.so.2 \
            -DASOUND_LIB=$LA/libasound.so.2 -DUDEV_LIB=$LA/libudev.so.1
        unset LINUX_ARCH
    fi
fi

runtime() {     # runtime PROCESSOR SHA256
    [ ! -f appimage/runtime-$1 ] || return 0
    mkdir -p appimage
    curl -L --fail -o appimage/runtime-$1.part "$RUNTIME_URL-$1"
    [ "$(shasum -a 256 appimage/runtime-$1.part | cut -d' ' -f1)" = "$2" ] ||
        { echo "setup: the AppImage runtime's checksum is not the pinned one ($1)" >&2; rm -f appimage/runtime-$1.part; exit 1; }
    mv appimage/runtime-$1.part appimage/runtime-$1
    echo "[ok] AppImage runtime ($1)"
}
[ -z "$DO_X64" ] || runtime x86_64 $RUNTIME_X64_SHA256
[ -z "$DO_ARM" ] || runtime aarch64 $RUNTIME_ARM_SHA256
