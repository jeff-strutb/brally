#!/bin/sh
# linuxcc.sh: clang aimed at 64-bit Linux, linking with LLVM's ld.lld.
#   env: LINUX_ARCH  x86_64 (default) | arm64
#   x86_64  against the Steam Runtime 3 ("sniper", Debian 11, glibc 2.31) SDK
#           sysroot: what it builds runs on the Steam Deck and on any x86-64
#           Linux with glibc 2.31 or later
#   arm64   against Ubuntu 22.04's C library and headers (glibc 2.35): any
#           64-bit ARM Linux with that or later (Raspberry Pi OS 12, Asahi, ...)
# Both sysroots, and SDL 3 for each: tools/toolchains/linux/setup.sh.
# A Linux build of the game:
#   CC=ports/brally/tools/linuxcc.sh HOST=linux RENDER=vulkan ports/brally/link64.sh
# As a C++ driver (the link): ports/brally/tools/linuxcc.sh --driver-mode=g++
D=$(cd "$(dirname "$0")/../../.." && pwd)
case "${LINUX_ARCH:-x86_64}" in
  x86_64) SR=${LINUX_SYSROOT:-$D/tools/toolchains/linux/sysroot}
          # -march=x86-64-v2 and -fno-math-errno as wincc.sh: floorf, lrint and
          # sqrtf compile to one instruction each; both are exact
          FL="--target=x86_64-linux-gnu -march=x86-64-v2";;
  arm64)  SR=${LINUX_SYSROOT_ARM64:-$D/tools/toolchains/linux/sysroot-arm64}
          # (a plain char is unsigned on ARM Linux; the games' are signed)
          FL="--target=aarch64-linux-gnu -fsigned-char -isystem $D/tools/toolchains/linux/headers-arm64";;
  *) echo "linuxcc.sh: LINUX_ARCH is x86_64 or arm64 (got $LINUX_ARCH)" >&2; exit 2;;
esac
[ -d "$SR/usr/include" ] || { echo "linuxcc.sh: no sysroot at $SR (tools/toolchains/linux/setup.sh)" >&2; exit 1; }
LLD=${LD_LLD:-$(command -v ld.lld || echo /opt/homebrew/opt/lld/bin/ld.lld)}
[ -x "$LLD" ] || { echo "linuxcc.sh: no ld.lld (brew install lld)" >&2; exit 1; }
exec clang $FL -Wno-unused-command-line-argument --sysroot="$SR" --ld-path="$LLD" -fno-math-errno "$@"
