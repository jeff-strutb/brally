#!/bin/sh
# Link Top Gear Rally Remastered: Top Gear Rally's menus with Boss Rally's
# engine running the races, one executable over one host (README.md).
#   the games:  Top Gear Rally (ports/tgrally/link.sh) and Boss Rally
#               (ports/brally/link64.sh) as Remastered changes them (tree.sh:
#               the two ports, its own files over them, its patches applied,
#               in OUT/tree), each built there as a library (HOST=lib) and
#               linked into one object with its own thunks to the host
#               (platform/thunks.c) and only its entry points global: the two
#               share some hundred function names
#   the host:   one real host under both (host/macos, host/windows, host/linux,
#               host/null, the iPhone app's Swift: ios/Sources, or the Android
#               app's: android/), shared out by platform/mux.c;
#               platform/main.c is the process
#
#   env: HOST    null (default, headless) | macos | windows | linux (SDL 3:
#                CC=ports/brally/tools/linuxcc.sh) |
#                ios (libgames.a for the iPhone app, ios/build.sh: CC=ports/remastered/ios/cc.sh;
#                main() is rm_main, run on a thread of the app's) |
#                android (libremastered.so for the Android app, android/package.sh:
#                CC=ports/brally/tools/androidcc.sh; main() is rm_main, run on SDL's thread)
#        RENDER  null (default) | metal (HOST=macos) | vulkan | gl (OpenGL 3.3; offscreen
#                on macOS, for checks) | d3d (Windows: Direct3D 12 where the machine has
#                it, else 11) |
#                soft (deprecated: the CPU reference the renderers are checked against)
#        CC      a compiler aimed at Windows (ports/brally/tools/wincc.sh) links
#                "Top Gear Rally Remastered.exe"; one aimed at Linux
#                (ports/brally/tools/linuxcc.sh; LINUX_ARCH=arm64: for ARM) the
#                Linux executable
#        OUT     build directory (default build/remastered/HOST-RENDER)
#        TGR_ROM Top Gear Rally's ROM, taken for the conversion (ports/tgrally/link.sh)
#        ROMDATA embed (default) | file.  embed: link, run the program with --convert
#                (both cartridges' data converted once into tgrdata.bin and tgrdata-jpn.bin
#                in OUT: this machine must be able to run it) and link again with them
#                inside.  file: no data in the program (what the release builder ships;
#                it runs remastered --convert DIR for the player's own ROMs)
#        DLL     Boss Rally's BRGlide.dll, its data built in (ports/brally/link64.sh)
set -e
cd "$(dirname "$0")/../.."
HOST=${HOST:-null}
RENDER=${RENDER:-null}
OUT=${OUT:-build/remastered/$HOST-$RENDER}
case "$OUT" in build/*) ;; *) echo "link: OUT must be under build/ (got $OUT)" >&2; exit 2;; esac
CC=${CC:-clang}
R=ports/remastered/platform
T=$OUT/tree                           # the two ports as Remastered builds them (tree.sh)
H=$T/ports/brally/platform/host
. ports/brally/tools/target.sh        # (the target's processor, its SDL 3 and binutils)
LINUX=                                # (Linux, or Android)
case "$TARGET_OS" in
  windows|macos) OS=$TARGET_OS;;
  linux|android) OS=elf; LINUX=1;;
  *)             OS=elf;;
esac
case "$HOST" in
  null) ;;
  macos) [ $OS = macos ] || { echo "link: HOST=macos needs a compiler for macOS" >&2; exit 2; };;
  windows) [ $OS = windows ] || { echo "link: HOST=windows needs CC=ports/brally/tools/wincc.sh" >&2; exit 2; };;
  linux) [ $TARGET_OS = linux ] || { echo "link: HOST=linux needs CC=ports/brally/tools/linuxcc.sh" >&2; exit 2; };;
  android) [ $TARGET_OS-$RENDER = android-vulkan ] || { echo "link: HOST=android needs CC=ports/brally/tools/androidcc.sh and RENDER=vulkan" >&2; exit 2; };;
  ios) [ $OS = macos ] || { echo "link: HOST=ios needs CC=ports/remastered/ios/cc.sh" >&2; exit 2; };;
  *) echo "link: unknown HOST $HOST" >&2; exit 2;;
esac
mkdir -p $OUT/plat
case "$CC" in /*|*/*) CC=$(cd "$(dirname "$CC")" && pwd)/$(basename "$CC");; esac   # (the ports' scripts run in the tree)

# ---- the two games, as libraries ----------------------------------------------------
ports/remastered/tree.sh make $T
LIB=build/lib                         # under the tree
# Top Gear Rally twice: from the USA cartridge (Menus TGR (USA)) and from
# Japan's (TGR (PAL/Japan)), each with what it takes from the other
# cartridge (tools/regionextras.py: its front-end tune, its three cars); the
# second's entry points tgrp_* (platform/rm_tgrp.h).  The USA and Japan ROMs.
PY=${PYTHON:-.venv/bin/python}
$PY ports/remastered/tools/regionextras.py usa $OUT/extras-usa.bin
$PY ports/remastered/tools/regionextras.py jpn $OUT/extras-jpn.bin
# On Windows the two name their data alike, and clang's .refptr stub for each
# datum is link-once by that name: the link would keep the first library's
# and leave the second's code pointing at nothing. Direct references need none.
DIRECT=
[ $OS != windows ] || DIRECT=-fno-auto-import
RM_EXTRAS=$(pwd)/$OUT/extras-usa.bin RM_CFLAGS="$DIRECT" OUT=$LIB/tgrally HOST=lib RENDER=$RENDER CC=$CC $T/ports/tgrally/link.sh
RM_EXTRAS=$(pwd)/$OUT/extras-jpn.bin TGR_REGION=jpn RM_CFLAGS="-include $(pwd)/$R/rm_tgrp.h -DTGR_RM_EN=1 $DIRECT" \
  OUT=$LIB/tgrally-jpn HOST=lib RENDER=$RENDER CC=$CC $T/ports/tgrally/link.sh
OUT=$LIB/brally HOST=lib RENDER=$RENDER CC=$CC $T/ports/brally/link64.sh

# ---- each as one object: its thunks in, only its entry points global ----------------
XFLAGS=
# the window's Metal layer (host/macos, the iPhone app's Swift) for the Metal renderers
case "$HOST" in macos|ios) XFLAGS=-DMUX_METAL_LAYER;; esac
case $OS in macos) PFX=_;; *) PFX=;; esac
lump() {   # lump NAME LIB ENGINE SYMBOLS...
    name=$1; lib=$(pwd)/$2; eng=$3; shift 3
    d=$OUT/$name.x
    rm -rf $d && mkdir -p $d
    (cd $d && $BINAR x "$lib")
    $CC -O2 ${GFLAG:--g} -std=gnu11 -Wall -I$H $XFLAGS -DENGINE=$eng -c $R/thunks.c -o $d/zz_mux_thunks.o
    for s in "$@"; do echo "$PFX$s"; done > $OUT/$name.exp
    # (Windows: what a game defines selectany, as <initguid.h> defines the COM
    # interfaces' IDs, stays global: made local, the other objects' copies of
    # it are dropped for it and left undefined)
    [ $OS = windows ] && x86_64-w64-mingw32-nm $d/*.o 2>/dev/null |
        awk '$3 ~ /^\.rdata\$/ { c[substr($3, 8)] = 1 } $2 == "R" { r[$3] = 1 }
             END { for (n in r) if (n in c) print n }' | sort -u >> $OUT/$name.exp
    case $OS in
      macos)   SEG=
               # (the iPhone app: the games' variables in a segment of their own, which its setup puts back
               # as it was: ios/Sources/Setup.c)
               [ "$HOST" != ios ] || for s in data bss common; do SEG="$SEG -Wl,-rename_section,__DATA,__$s,__GAMES,__$s"; done
               $CC -r -nostdlib $SEG -Wl,-exported_symbols_list,$OUT/$name.exp -o $OUT/$name.o $d/*.o;;
      windows) x86_64-w64-mingw32-ld -r -o $OUT/$name.o $d/*.o
               # (clang's address-significance table: a link drops it, ld -r keeps it as a section)
               x86_64-w64-mingw32-objcopy --remove-section=.llvm_addrsig --keep-global-symbols=$OUT/$name.exp $OUT/$name.o;;
      elf)     if [ -n "$LINUX" ]; then      # (from the Mac: LLVM's linker, an objcopy that reads ELF)
                 LD_R=${LD_R:-$(command -v ld.lld || echo /opt/homebrew/opt/lld/bin/ld.lld)}
                 OBJCOPY=${OBJCOPY:-$BINOBJCOPY}
               fi
               ${LD_R:-ld} -r -o $OUT/$name.o $d/*.o
               ${OBJCOPY:-objcopy} --remove-section=.llvm_addrsig --keep-global-symbols=$OUT/$name.exp $OUT/$name.o;;
    esac
    rm -rf $d
}
# (and what a touch host asks of each: ios/Sources/Bridge.h)
# (and the Remaster Options': options.c, mux.c)
lump tgrally $T/$LIB/tgrally/libtgrally.a tgr tgr_main tgr_race_engine tgr_menus_engine tgr_flag tgr_flag_set \
    tgr_view_driving tgr_touch_tap tgr_touch_swipe tgr_touch_press tgr_touch_can_back tgr_pointer tgr_pointer_wanted tgr_audio_lowpass tgr_race_speed \
    tgr_music_mute tgr_other_engine tgr_boot_to_menu tgr_font_get rm_car_name_br tgr_pack_embed
lump tgrally-jpn $T/$LIB/tgrally-jpn/libtgrally.a tgrp tgrp_main tgrp_race_engine tgrp_menus_engine tgrp_flag tgrp_flag_set \
    tgrp_view_driving tgrp_touch_tap tgrp_touch_swipe tgrp_touch_press tgrp_touch_can_back tgrp_pointer tgrp_pointer_wanted tgrp_audio_lowpass \
    tgrp_race_speed tgrp_music_mute tgrp_other_engine tgrp_boot_to_menu tgrp_pack_embed
lump brally $T/$LIB/brally/libbrally.a br br_main br_race_serve br_race_run br_menus_run br_race_driving br_race_key \
    br_race_tap br_race_click br_flag_set br_view_set br_music_gain br_effects_quiet br_music_volume br_effects_gain br_race_quit \
    br_race_restart rm_sign_texel_aspect

# ---- the host and the process -----------------------------------------------------------
SRCS="$R/mux.c $R/main.c $R/options.c $R/pace.c $R/controls.c $R/progress.c $R/pause.c $R/saves.c $R/overlay.c $R/ui.c $R/brlogo.c $R/signlogos.c $T/ports/brally/platform/render/brr_png.c"
# the network game (net/rm_net.h); a UDP socket for each system, the links between phones on the iPhone
SRCS="$SRCS $R/net/net_session.c $R/net/net_input.c $R/net/net_sock.c $R/net/net_name.c"
# the pause screen's overlay, in the renderers' API (overlay.h)
case "$RENDER" in
  metal)  SRCS="$SRCS $R/ov_metal.m";;
  vulkan) SRCS="$SRCS $R/ov_vulkan.c";;
  gl)     SRCS="$SRCS $R/ov_gl.c";;
  d3d)    D3DC=$T/ports/brally/platform/render/d3d/d3d_common.c   # (the lumped games keep theirs to themselves)
          SRCS="$SRCS $R/ov_d3d12.c $R/ov_d3d11.c $D3DC";;
esac
case $OS in
  windows) SRCS="$SRCS $H/win32/host_win32.c $R/net/udp_win32.c"; EXE=.exe; LDXX=${LDCXX:-x86_64-w64-mingw32-g++}
           OSLIBS="-static -lws2_32";;
  *)       SRCS="$SRCS $H/posix/host_posix.c $R/net/udp_posix.c"; EXE=; LDXX=${LDCXX:-clang++}; OSLIBS="-lz -lpthread"
           if [ -n "$LINUX" ]; then         # (libstdc++, libgcc and zlib in it; the rest the system's)
             LDXX=${LDCXX:-$CC --driver-mode=g++}
             OSLIBS="$ZLIBA -static-libstdc++ -static-libgcc -lpthread -ldl -lm -lrt"
           fi
           if [ $TARGET_OS = android ]; then   # (one library, on pages of 16 KB as well as 4)
             OSLIBS="$ZLIBA -static-libstdc++ -landroid -llog -lOpenSLES -ldl -lm"
             LDFLAGS_RM="$LDFLAGS_RM -shared -Wl,--no-undefined -Wl,-z,max-page-size=16384 -Wl,--gc-sections
                         -Wl,-soname,libremastered.so -Wl,--version-script=ports/remastered/android/exports.map"
           fi;;
esac
LIBS=
case "$HOST" in
  null)    SRCS="$SRCS $H/null/host_null.c"
           # headless Metal (frames drawn offscreen): the frameworks the renderer uses
           [ "$RENDER" = metal ] && LIBS="-framework Metal -weak_framework MetalFX -framework QuartzCore -framework ImageIO -framework CoreGraphics -framework Foundation";;
  ios)     SRCS="$SRCS $R/net/near.c $R/net/near_ios.m $R/net/direct_ios.m";;   # (the host: the app's Swift, ios/Sources)
  macos)   SRCS="$SRCS $H/macos/host_macos.m"
           LIBS="-framework Cocoa -framework AudioToolbox -framework CoreAudio -framework GameController -framework CoreHaptics -framework QuartzCore -framework Metal -weak_framework MetalFX -framework ImageIO -framework AVFoundation";;
  windows) TW=tools/toolchains/windows
           [ -f $TW/sdl3/lib/libSDL3.a ] || { echo "link: no SDL 3 for the controllers (tools/toolchains/windows/setup.sh)" >&2; exit 2; }
           SRCS="$SRCS $H/windows/host_windows.c $H/sdl/sdl_pads.c"
           LIBS="-lgdi32 -luser32 -lshell32 -lole32 -luuid -lmfplat -lmfreadwrite -lmfuuid -mwindows \
                 $TW/sdl3/lib/libSDL3.a -lkernel32 -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 -lversion -luuid -ladvapi32 -lsetupapi -lshell32 -ldinput8";;
  linux)   [ -f $SDL3/lib/libSDL3.a ] || { echo "link: no SDL 3 (tools/toolchains/linux/setup.sh)" >&2; exit 2; }
           SRCS="$SRCS $H/linux/host_linux.c $H/sdl/sdl_pads.c $H/sdl/flac_stream.c"
           LIBS="$SDL3/lib/libSDL3.a";;
  android) [ -f $SDL3/lib/libSDL3.a ] || { echo "link: no SDL 3 (tools/toolchains/android/setup.sh)" >&2; exit 2; }
           SRCS="$SRCS ports/remastered/android/setup_android.c $(echo ports/setup/core/*.c)"      # (the first launch's setup)
           SRCS="$SRCS ports/remastered/android/host_android.c $H/sdl/sdl_pads.c $H/sdl/flac_stream.c"
           LIBS="$SDL3/lib/libSDL3.a";;
esac
VKLIBS=
[ $TARGET_OS != android ] || EXE=.so
if [ "$RENDER" = vulkan ]; then
  if [ $OS = windows ]; then
    # vulkan-1.dll through an import library made from the functions both
    # renderers and the pause screen's overlay call (no Vulkan SDK needed to build)
    { echo "LIBRARY vulkan-1.dll"; echo "EXPORTS"
      cat $T/ports/tgrally/platform/render/vulkan/rdr_vulkan.c $T/ports/brally/platform/render/vulkan/brr_vulkan.c \
          $R/ov_vulkan.c |
        grep -o 'vk[A-Z][A-Za-z0-9]*(' | tr -d '(' | sort -u; } > $OUT/vulkan-1.def
    x86_64-w64-mingw32-dlltool -d $OUT/vulkan-1.def -l $OUT/libvulkan-1.a
    VKLIBS="-L$OUT -lvulkan-1"
  elif [ -n "$LINUX" ]; then
    VKLIBS=-lvulkan                   # the sysroot's loader (libvulkan.so.1)
  else
    VK=${VULKAN_SDK:-$(brew --prefix 2>/dev/null)}
    VKLIBS="-L$VK/lib -lvulkan"
  fi
fi
if [ "$RENDER" = d3d ]; then   # (d3d12.dll and d3dcompiler_47.dll: loaded at run time)
  [ $OS = windows ] || { echo "link: RENDER=d3d is Windows' (CC=ports/brally/tools/wincc.sh)" >&2; exit 2; }
  VKLIBS="-ld3d11 -ldxgi"
fi
if [ "$RENDER" = gl ]; then   # (each game's renderer finds its functions at run time: gl_ctx.c)
  if [ $OS = windows ]; then VKLIBS="-lopengl32 -lgdi32"; elif [ -n "$LINUX" ]; then VKLIBS=; else VKLIBS="-framework OpenGL"; fi
fi
OBJS=
for s in $SRCS; do
  o=$OUT/plat/$(basename "$s").o
  case "$s" in *.m) X="-x objective-c -fobjc-arc";; *) X=;; esac
  case "$HOST" in ios|android) [ "$s" = $R/main.c ] && X=-Dmain=rm_main;; esac   # (the app owns main())
  case "$s" in */setup_android.c|ports/setup/core/*) X="-Iports/setup/core";; esac
  # the host and the multiplexer see the real system headers, not either game's
  # (the options see each game's switches: tgr_view.h, br_flags.h)
  [ "$s" = $R/options.c ] && X="-I$T/ports/tgrally/platform/include -I$T/ports/brally/platform/include"
  # the Linux host: SDL's headers, and the window made for the renderer; the
  # controllers (Linux, Windows): SDL's headers
  if [ "$s" = $H/linux/host_linux.c ] || [ "$s" = ports/remastered/android/host_android.c ] || [ "$s" = $H/sdl/flac_stream.c ] ||
     { [ "$s" = $H/sdl/sdl_pads.c ] && [ -n "$LINUX" ]; }; then
    X="-I$H/sdl -I$(pwd)/$SDL3/include"
    case "$RENDER" in vulkan) X="$X -DHOST_LINUX_VULKAN";; gl) X="$X -DHOST_LINUX_GL";; esac
  elif [ "$s" = $H/windows/host_windows.c ] || [ "$s" = $H/sdl/sdl_pads.c ]; then
    X="-I$H/sdl -I$(pwd)/tools/toolchains/windows/sdl3/include"
  elif [ "$s" = $R/ov_d3d12.c ] || [ "$s" = $R/ov_d3d11.c ]; then
    X="-I$T/ports/brally/platform/render"
  elif [ "$s" = $R/ov_vulkan.c ] && [ -z "$LINUX" ]; then   # (Linux: the sysroot's headers)
    X="-I${VULKAN_SDK:-$(brew --prefix 2>/dev/null)}/include"
  fi
  $CC -O2 ${GFLAG:--g} -std=gnu11 -Wall $X -I$H -I$R -I$R/net $XFLAGS -c "$s" -o "$o"
  OBJS="$OBJS $o"
done
if [ $OS = windows ]; then          # name, version and manifest
  $H/windows/game_rc.sh "Top Gear Rally Remastered" "Top Gear Rally Remastered.exe" $OUT/plat/game.res.o
  OBJS="$OBJS $OUT/plat/game.res.o"
  # the window's icon, beside the exe (host/windows reads icon.ico there)
  ${PYTHON:-.venv/bin/python} -c "import sys; from PIL import Image; Image.open(sys.argv[1]).save(sys.argv[2], sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])" \
      $R/../icon.png $OUT/icon.ico
fi
if [ "$HOST" = ios ]; then
  rm -f $OUT/libgames.a
  ar rcs $OUT/libgames.a $OUT/tgrally.o $OUT/tgrally-jpn.o $OUT/brally.o $OBJS
  echo "archived $OUT/libgames.a (host ios, renderer $RENDER)"
  exit 0
fi
$LDXX ${LDFLAGS_RM} -o "$OUT/remastered$EXE" $OUT/tgrally.o $OUT/tgrally-jpn.o $OUT/brally.o $OBJS $LIBS $VKLIBS $OSLIBS
if [ "${ROMDATA:-embed}" = embed ]; then
  # Top Gear Rally's data is converted once, here, by running the program, then linked in
  HOSTOS=$(uname -s); case "$HOSTOS" in MINGW*|MSYS*|CYGWIN*) HOSTOS=Windows;; esac
  case $OS in macos) TOS=Darwin;; windows) TOS=Windows;; *) TOS=Linux;; esac
  if [ "$TOS" != "$HOSTOS" ] || { [ "$TOS" != Darwin ] && [ "$(${CC%% *} -dumpmachine | cut -d- -f1)" != "$(uname -m)" ]; }; then
    echo "link: ROMDATA=embed converts the game's data by running the program, which cannot run here: build with" >&2
    echo "      ROMDATA=file and make the data on the target: remastered --convert DIR" >&2
    exit 2
  fi
  rm -f $OUT/tgrdata.bin $OUT/tgrdata-jpn.bin
  TGR_ROMDATA=$(pwd)/$T/$LIB/tgrally/assets/romdata.bin TGRP_ROMDATA=$(pwd)/$T/$LIB/tgrally-jpn/assets/romdata.bin \
    "$OUT/remastered$EXE" --convert $OUT
  cat > $OUT/plat/rmpack.S <<EOF
/* Top Gear Rally's converted data, both cartridges', built in (link.sh) */
#ifdef __APPLE__
#define SYM(x) _##x
    .section __DATA,__const
#else
#define SYM(x) x
    .section .rodata
#endif
    .globl SYM(rm_pack_usa)
    .globl SYM(rm_pack_usa_end)
    .globl SYM(rm_pack_jpn)
    .globl SYM(rm_pack_jpn_end)
    .p2align 4
SYM(rm_pack_usa):
    .incbin "$(pwd)/$OUT/tgrdata.bin"
SYM(rm_pack_usa_end):
    .p2align 4
SYM(rm_pack_jpn):
    .incbin "$(pwd)/$OUT/tgrdata-jpn.bin"
SYM(rm_pack_jpn_end):
EOF
  $CC -c $OUT/plat/rmpack.S -o $OUT/plat/rmpack.o
  $CC -O2 ${GFLAG:--g} -std=gnu11 -Wall -I$H -I$R $XFLAGS -DRM_PACK_EMBED -c $R/main.c -o $OUT/plat/main_embed.c.o
  OBJS=$(echo "$OBJS" | sed "s#$OUT/plat/main.c.o#$OUT/plat/main_embed.c.o#")
  $LDXX ${LDFLAGS_RM} -o "$OUT/remastered$EXE" $OUT/tgrally.o $OUT/tgrally-jpn.o $OUT/brally.o $OUT/plat/rmpack.o $OBJS $LIBS $VKLIBS $OSLIBS
fi
if [ $OS = windows ] && x86_64-w64-mingw32-nm "$OUT/remastered$EXE" | grep -q ' U \.refptr\.'; then
  echo "link: FAIL: .refptr stubs dropped for another library's (DIRECT above)" >&2
  exit 1
fi
echo "linked $OUT/remastered$EXE (host $HOST, renderer $RENDER)"
