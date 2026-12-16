#!/bin/sh
# Link Top Gear Rally: the core (build.sh), the symbol table and arena
# generated from the source (tools/globals.py), the platform layer, and one
# host (shared with the Boss Rally port: ports/brally/platform/host).
#   env: HOST    null (default, headless) | macos | windows | linux (SDL 3: needs
#                CC=ports/brally/tools/linuxcc.sh) | lib (a static library,
#                libtgrally.a, for an app that brings its own host; main() is tgr_main)
#        RENDER  null (default) | soft (deprecated: the CPU reference the renderers
#                are checked against) | metal (needs HOST=macos) | d3d (Windows: Direct3D 12,
#                else 11) | vulkan (Linux; macOS through MoltenVK: VULKAN_SDK, else
#                Homebrew's) | gl (OpenGL 3.3; offscreen on macOS, for checks)
#        CC      a compiler aimed at Windows (ports/brally/tools/wincc.sh) links
#                tgrally.exe: host/win32 replaces host/posix; one aimed at Linux
#                (ports/brally/tools/linuxcc.sh) the Linux executable
#        OUT     build directory (default build/tgrally/HOST-RENDER, -eur or -jpn added)
#        TGR_REGION usa (default) | eur | jpn: the cartridge it is built from
#        TGR_ROM your cartridge's ROM (default reference/tgrally/Top Gear Rally (USA).z64):
#                its data is converted once, when the game is built (tools/assets.py
#                takes it from the ROM, the game's own --convert makes it native: os/pack.c);
#                the game needs no ROM once built
#        ROMDATA embed (default) | file.  embed: link the game, run it with --convert
#                (on this machine: a target that cannot run here needs file), and
#                link it again with the converted data (tgrdata.bin) inside.  file:
#                the executable carries no data and reads tgrdata.bin at start-up
#                (os/pack.c); what the release builder ships, and the builder
#                makes tgrdata.bin with --convert when it builds the player's copy.
#                With HOST=lib the app links and converts (ports/remastered).
set -e
cd "$(dirname "$0")/../.."
HOST=${HOST:-null}
RENDER=${RENDER:-null}
TGR_REGION=${TGR_REGION:-usa}
case "$TGR_REGION" in usa) SUF=;; eur|jpn) SUF=-$TGR_REGION;; *) echo "link: TGR_REGION is usa, eur or jpn" >&2; exit 2;; esac
export TGR_REGION
OUT=${OUT:-build/tgrally/$HOST-$RENDER$SUF}
case "$OUT" in build/*) ;; *) echo "link: OUT must be under build/ (got $OUT)" >&2; exit 2;; esac
export OUT
CC=${CC:-clang}
# the target's own symbol and struct conventions for the generated tables
TGR_TARGET=$($CC -dumpmachine 2>/dev/null); export TGR_TARGET
P=ports/tgrally/platform
H=ports/brally/platform/host
PFLAGS="-O2 ${GFLAG:--g} -std=gnu11 -Wall -Wno-unused-function -ffp-contract=off -fno-strict-aliasing \
  -I$P/include -I$P/os -I$H -Iports/brally/platform/render -Iports/tgrally/include \
  -DTGR_REGION_$(echo $TGR_REGION | tr a-z A-Z)=1 -include $OUT/gen/tgr_region.h"
mkdir -p $OUT/plat

ports/tgrally/build.sh
if grep -q '^FAIL' $OUT/compile.txt; then
  grep '^FAIL' $OUT/compile.txt >&2
  echo "link: core TUs failed to compile; not linking" >&2
  exit 1
fi
# can the game this builds run here (to convert its data, ROMDATA=embed)?
HOSTOS=$(uname -s); HOSTARCH=$(uname -m)
case "$HOSTOS" in MINGW*|MSYS*|CYGWIN*) HOSTOS=Windows;; esac
case "$HOSTARCH" in aarch64) HOSTARCH=arm64;; amd64) HOSTARCH=x86_64;; esac
case "$TGR_TARGET" in *mingw*|*windows*) TOS=Windows;; *linux*) TOS=Linux;; *apple*|*darwin*) TOS=Darwin;; *) TOS=;; esac
TARCH=${TGR_TARGET%%-*}; case "$TARCH" in aarch64) TARCH=arm64;; amd64) TARCH=x86_64;; esac
CANRUN=
if [ "$TOS" = "$HOSTOS" ] && { [ "$TOS" = Darwin ] || [ "$TARCH" = "$HOSTARCH" ]; }; then CANRUN=1; fi
if [ "${ROMDATA:-embed}" = embed ] && [ "$HOST" != lib ] && [ -z "$CANRUN" ]; then
  echo "link: ROMDATA=embed converts the game's data by running the game, which cannot run here ($TGR_TARGET): build" >&2
  echo "      with ROMDATA=file and make the data on the target: tgrally --convert OUT (TGR_ROMDATA names the cartridge's data)" >&2
  exit 2
fi
$CC -c $PFLAGS -fno-builtin -w $OUT/gen/tgr_syms.c -o $OUT/plat/tgr_syms.o
$CC -c $OUT/gen/objects.s -o $OUT/plat/objects.o
ROMDATA=${ROMDATA:-embed}
if [ "$ROMDATA" = embed ]; then
  # the cartridge's data as the conversion reads it ($OUT/assets/romdata.bin): never linked in
  ${PYTHON:-.venv/bin/python} ports/tgrally/tools/assets.py $OUT/assets
  BLOB=
else
  BLOB=
fi

SRCS="$P/os/romdata.c $P/os/lift.c $P/os/pack_stub_sounds.c $P/os/thread.c $P/os/io.c $P/os/si.c $P/os/main.c \
      $P/audio/mixer.c $P/audio/out.c $P/gfx/gfx.c $P/gfx/rcp.c $P/libc/xprintf.c $P/libc/bstring.c \
      ports/brally/platform/render/brr_png.c"
# the OS layer under the host: Windows or POSIX (Linux: POSIX)
LINUX=
case "$TGR_TARGET" in
  *mingw*|*windows*) OSHOST=$H/win32/host_win32.c; EXE=.exe; LD=${LD_TGR:-x86_64-w64-mingw32-gcc}
                     OSLIBS="-static -lws2_32"; ZLIB=;;
  *linux*)          OSHOST=$H/posix/host_posix.c; EXE=; LD=$CC; LINUX=1
                     TL=tools/toolchains/linux; SL=$TL/sysroot/usr/lib/x86_64-linux-gnu
                     OSLIBS="-static-libgcc -lpthread -ldl -lm -lrt"; ZLIB=$SL/libz.a;;
  *)                 OSHOST=$H/posix/host_posix.c; EXE=; LD=$CC; OSLIBS=; ZLIB=-lz;;
esac
SRCS="$SRCS $OSHOST $P/os/pack.c $P/os/packos.c $P/os/conv_stubs.c"
case "$RENDER" in
  null)  SRCS="$SRCS $P/render/null/rdr_null.c";;
  soft)  SRCS="$SRCS $P/render/soft/rdr_soft.c";;
  metal) SRCS="$SRCS $P/render/metal/rdr_metal.m";;
  vulkan) SRCS="$SRCS $P/render/vulkan/rdr_vulkan.c";;
  d3d)   [ -n "$EXE" ] || { echo "link: RENDER=d3d is Windows' (CC=ports/brally/tools/wincc.sh)" >&2; exit 2; }
         SRCS="$SRCS $P/render/d3d/rdr_d3d.c $P/render/d3d/rdr_d3d12.c $P/render/d3d/rdr_d3d11.c \
               ports/brally/platform/render/d3d/d3d_common.c";;   # Boss Rally's shader compiler and window helpers
  gl)    SRCS="$SRCS $P/render/gl/rdr_gl.c ports/brally/platform/render/gl/gl_ctx.c";;   # Boss Rally's context
  *) echo "link: unknown RENDER $RENDER" >&2; exit 2;;
esac
VKLIBS=
if [ "$RENDER" = vulkan ] && [ -n "$LINUX" ]; then
  VKLIBS=-lvulkan                                 # the sysroot's headers and loader (libvulkan.so.1)
elif [ "$RENDER" = vulkan ]; then
  VK=${VULKAN_SDK:-$(brew --prefix 2>/dev/null)}
  PFLAGS="$PFLAGS -I$VK/include"
  if [ -n "$EXE" ]; then
    # Windows: vulkan-1.dll through an import library made from the functions
    # the renderer calls (no Vulkan SDK needed to build)
    { echo "LIBRARY vulkan-1.dll"; echo "EXPORTS"
      grep -o 'vk[A-Z][A-Za-z0-9]*(' $P/render/vulkan/rdr_vulkan.c | tr -d '(' | sort -u; } > $OUT/vulkan-1.def
    x86_64-w64-mingw32-dlltool -d $OUT/vulkan-1.def -l $OUT/libvulkan-1.a
    VKLIBS="-L$OUT -lvulkan-1"
  else
    VKLIBS="-L$VK/lib -lvulkan"
  fi
fi
D3DLIBS=
if [ "$RENDER" = d3d ]; then D3DLIBS="-ld3d11 -ldxgi -luuid"; fi   # d3d12.dll is loaded at start-up
GLLIBS=
if [ "$RENDER" = gl ]; then
  if [ -n "$EXE" ]; then GLLIBS="-lopengl32 -lgdi32"; elif [ -n "$LINUX" ]; then GLLIBS=; else GLLIBS="-framework OpenGL"; fi
fi
LIBS="$ZLIB"
case "$HOST" in
  null)  SRCS="$SRCS $H/null/host_null.c"
         # Metal without a window: frames drawn offscreen (shots, measurements)
         [ "$RENDER" = metal ] && LIBS="$LIBS -framework Metal -framework QuartzCore -framework Foundation";;
  macos) SRCS="$SRCS $H/macos/host_macos.m"
         LIBS="$LIBS -framework Cocoa -framework AudioToolbox -framework CoreAudio -framework GameController -framework CoreHaptics -framework QuartzCore -framework Metal -framework AVFoundation";;
  linux) [ -n "$LINUX" ] || { echo "link: HOST=linux needs CC=ports/brally/tools/linuxcc.sh" >&2; exit 2; }
         [ -f $TL/sdl3/lib/libSDL3.a ] || { echo "link: no SDL 3 (tools/toolchains/linux/setup.sh)" >&2; exit 2; }
         SRCS="$SRCS $H/linux/host_linux.c $H/sdl/sdl_pads.c"
         HOSTFLAGS="-I$H/sdl -I$TL/sdl3/include"
         case "$RENDER" in vulkan) HOSTFLAGS="$HOSTFLAGS -DHOST_LINUX_VULKAN";; gl) HOSTFLAGS="$HOSTFLAGS -DHOST_LINUX_GL";; esac
         LIBS="$LIBS $TL/sdl3/lib/libSDL3.a $SL/libFLAC.a $SL/libogg.a";;
  lib)   ;;                                    # the app's own
  windows) TW=tools/toolchains/windows
           [ -f $TW/sdl3/lib/libSDL3.a ] || { echo "link: no SDL 3 for the controllers (tools/toolchains/windows/setup.sh)" >&2; exit 2; }
           SRCS="$SRCS $H/windows/host_windows.c $H/sdl/sdl_pads.c"
           HOSTFLAGS="-I$H/sdl -I$TW/sdl3/include"
           LIBS="$LIBS -lgdi32 -luser32 -lshell32 -lole32 -luuid -lmfplat -lmfreadwrite -lmfuuid -mwindows \
                 $TW/sdl3/lib/libSDL3.a -lkernel32 -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 -lversion -luuid -ladvapi32 -lsetupapi -lshell32 -ldinput8";;
  *) echo "link: unknown HOST $HOST" >&2; exit 2;;
esac
OBJS=
for s in $SRCS; do
  o=$OUT/plat/$(echo "$s" | sed 's#/#__#g').o
  case "$s" in */render/metal/*) XF=-fobjc-arc;; *) XF=;; esac   # the Metal renderer is ARC
  [ "$HOST" = lib ] && [ "$s" = $P/os/main.c ] && XF=-Dmain=tgr_main   # the app owns main()
  if [ "$s" = $P/os/packos.c ]; then
    $CC -O2 ${GFLAG:--g} -std=gnu11 -Wall -I$P/os -c "$s" -o "$o"   # (the system's headers: os/packos.c)
  elif [ "$s" = "$OSHOST" ] || [ "$s" = "$H/windows/host_windows.c" ] || [ "$s" = "$H/linux/host_linux.c" ] ||
     [ "$s" = "$H/sdl/sdl_pads.c" ] || [ "$s" = ports/brally/platform/render/gl/gl_ctx.c ]; then
    # the OS layer sees the real system headers, not the game's
    $CC -O2 ${GFLAG:--g} -std=gnu11 -Wall -I$H $HOSTFLAGS -c "$s" -o "$o"
  elif case "$s" in */render/d3d/*) true;; *) false;; esac; then
    # Direct3D: the real Windows headers too, and Boss Rally's d3d/d3d_common.h
    $CC -O2 ${GFLAG:--g} -std=gnu11 -Wall -I$H -I$P/render -Iports/brally/platform/render -c "$s" -o "$o"
  else
    $CC -c $PFLAGS $XF "$s" -o "$o"
  fi
  OBJS="$OBJS $o"
done
# the core objects of the TUs build.sh compiled (not a stale one of a deleted TU)
CORE=$(sed "s#ports/tgrally/src/##; s#/#__#g; s#^#$OUT/obj/#; s#\$#.o#" $OUT/tus.txt)
if [ -n "$EXE" ] && [ "$HOST" != lib ]; then   # Windows: name, version and manifest
  $H/windows/game_rc.sh "Top Gear Rally" "Top Gear Rally.exe" $OUT/plat/game.res.o
  OBJS="$OBJS $OUT/plat/game.res.o"
fi
if [ "$HOST" = lib ]; then
  rm -f $OUT/libtgrally.a
  # the target's own archiver (the system one cannot index Windows objects)
  # (the Mac's own ar indexes Mach-O only; mingw-w64's reads ELF too)
  case "$EXE$LINUX" in .exe|1) AR=${AR:-x86_64-w64-mingw32-ar};; *) AR=${AR:-ar};; esac
  $AR rcs $OUT/libtgrally.a $CORE $OUT/plat/tgr_syms.o $OUT/plat/objects.o $BLOB $OBJS
  echo "archived $OUT/libtgrally.a (host $HOST, renderer $RENDER)"
  exit 0
fi
$LD ${LDFLAGS_TGR} -o $OUT/tgrally$EXE $CORE $OUT/plat/tgr_syms.o $OUT/plat/objects.o $BLOB $OBJS $LIBS $VKLIBS $D3DLIBS $GLLIBS $OSLIBS
if [ "$ROMDATA" = embed ]; then
  # the game converts the cartridge's data (once, here), then is linked with the result inside
  rm -f $OUT/tgrdata.bin
  TGR_ROMDATA=$(pwd)/$OUT/assets/romdata.bin $OUT/tgrally$EXE --convert $OUT/tgrdata.bin
  cat > $OUT/plat/tgrdata.S <<EOF
/* the game's converted data, built in (link.sh) */
#ifdef __APPLE__
#define SYM(x) _##x
    .section __DATA,__const
#else
#define SYM(x) x
    .section .rodata
#endif
    .globl SYM(tgr_pack_blob)
    .globl SYM(tgr_pack_blob_end)
    .p2align 4
SYM(tgr_pack_blob):
    .incbin "$(pwd)/$OUT/tgrdata.bin"
SYM(tgr_pack_blob_end):
EOF
  $CC -c $OUT/plat/tgrdata.S -o $OUT/plat/tgrdata.o
  PACKO=$OUT/plat/$(echo "$P/os/pack.c" | sed 's#/#__#g').o
  $CC -c $PFLAGS -DTGR_PACK_EMBED $P/os/pack.c -o $OUT/plat/pack_embed.o
  OBJS=$(echo "$OBJS" | sed "s#$PACKO#$OUT/plat/pack_embed.o#")
  $LD ${LDFLAGS_TGR} -o $OUT/tgrally$EXE $CORE $OUT/plat/tgr_syms.o $OUT/plat/objects.o $OUT/plat/tgrdata.o $OBJS $LIBS $VKLIBS $D3DLIBS $GLLIBS $OSLIBS
fi
echo "linked $OUT/tgrally$EXE (host $HOST, renderer $RENDER)"
