# target.sh: what a Linux or Android compiler builds for, and the parts of its
# toolchain a link needs.  Sourced by the ports' link scripts, from the
# repository's top, with CC set; sets
#   TARGET_OS   linux | android | windows | macos | other
#   TARGET_ARCH x86_64 | arm64
# and, for linux and android,
#   SDL3        the folder of the target's static SDL 3 (include, lib)
#   ZLIBA       its zlib
#   BINAR, BINOBJCOPY  an ar and an objcopy that read its objects (the Mac's
#               own read only Mach-O; mingw-w64's read x86-64 ELF too, not ARM's)
_triple=$($CC -dumpmachine 2>/dev/null)
case "$_triple" in
  *mingw*|*windows*) TARGET_OS=windows;;
  *android*)         TARGET_OS=android;;     # (before Linux: its kernel is Linux's and so is its name)
  *linux*)           TARGET_OS=linux;;
  *apple*|*darwin*)  TARGET_OS=macos;;
  *)                 TARGET_OS=other;;
esac
case "${_triple%%-*}" in aarch64|arm64) TARGET_ARCH=arm64;; *) TARGET_ARCH=x86_64;; esac
_llvm=
for _d in "$(brew --prefix llvm 2>/dev/null)/bin" /usr/lib/llvm*/bin /usr/bin; do
  [ -z "$_llvm" ] && [ -x "$_d/llvm-objcopy" ] && _llvm=$_d
done
case "$TARGET_OS-$TARGET_ARCH" in
  linux-x86_64) SDL3=tools/toolchains/linux/sdl3
                ZLIBA=tools/toolchains/linux/sysroot/usr/lib/x86_64-linux-gnu/libz.a
                BINAR=x86_64-w64-mingw32-ar; BINOBJCOPY=x86_64-w64-mingw32-objcopy;;
  linux-arm64)  SDL3=tools/toolchains/linux/sdl3-arm64
                ZLIBA=tools/toolchains/linux/sysroot-arm64/usr/lib/aarch64-linux-gnu/libz.a
                BINAR=$_llvm/llvm-ar; BINOBJCOPY=$_llvm/llvm-objcopy;;
  android-*)    [ $TARGET_ARCH = arm64 ] && SDL3=tools/toolchains/android/sdl3-arm64-v8a || SDL3=tools/toolchains/android/sdl3-x86_64
                ZLIBA=-lz                    # (the system's)
                _llvm=$($CC -print-prog-name=llvm-ar); _llvm=${_llvm%/*}
                BINAR=$_llvm/llvm-ar; BINOBJCOPY=$_llvm/llvm-objcopy;;
  windows-*)    BINAR=x86_64-w64-mingw32-ar; BINOBJCOPY=x86_64-w64-mingw32-objcopy;;
  *)            BINAR=ar; BINOBJCOPY=objcopy;;
esac
