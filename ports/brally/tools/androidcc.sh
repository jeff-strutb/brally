#!/bin/sh
# androidcc.sh: the Android NDK's clang aimed at 64-bit Android 8.0 (API 26,
# the first with AAudio) and later: ports/remastered/link.sh's CC for HOST=android.
#   env: ANDROID_ABI       arm64-v8a (default: phones and tablets) | x86_64
#                          (Chromebooks, PCs, the emulator on one)
#        ANDROID_NDK_HOME  the NDK (default: the newest in the SDK's ndk folder)
#        ANDROID_HOME      the SDK (default: Android Studio's place for it)
SDK=${ANDROID_HOME:-$HOME/Library/Android/sdk}
[ -d "$SDK" ] || SDK=$HOME/Android/Sdk
NDK=${ANDROID_NDK_HOME:-$(ls -d "$SDK"/ndk/* 2>/dev/null | sort -V | tail -1)}
case "${ANDROID_ABI:-arm64-v8a}" in
  # (a plain char is unsigned on ARM Android; the games' are signed)
  arm64-v8a) FL="--target=aarch64-linux-android26 -fsigned-char";;
  x86_64)    FL="--target=x86_64-linux-android26";;      # (its baseline is x86-64-v2 already)
  *) echo "androidcc.sh: ANDROID_ABI is arm64-v8a or x86_64 (got $ANDROID_ABI)" >&2; exit 2;;
esac
set -- "$NDK"/toolchains/llvm/prebuilt/*/bin/clang "$@"
[ -x "$1" ] || { echo "androidcc.sh: no NDK (set ANDROID_NDK_HOME, or install one in $SDK/ndk)" >&2; exit 1; }
CLANG=$1
shift
# (one shared library is made of it all, and shows only what it says it does)
exec "$CLANG" $FL -fPIC -fvisibility=hidden -fno-math-errno "$@"
