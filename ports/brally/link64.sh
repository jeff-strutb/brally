#!/bin/sh
# Link the portable 64-bit game: the core (build64.sh), the data lifted from
# the user's BRGlide.dll (tools/brally/datalift.py, generated under build/), and
# the platform layer for one host.
#   env: HOST   null (default, headless) | macos | windows | linux (SDL 3: needs
#               CC=ports/brally/tools/linuxcc.sh) | lib (a static library,
#               libbrally.a, for an app that brings its own host; main() is br_main)
#        RENDER null (default) | metal (metal needs HOST=macos) | vulkan (Vulkan headers
#               and loader: VULKAN_SDK, else Homebrew's; on macOS it runs on MoltenVK) |
#               gl (OpenGL 3.3 core; on macOS offscreen only, for checks) |
#               d3d (Windows: Direct3D 12 where the machine has it, else 11) |
#               soft (deprecated: the CPU reference the renderers are checked against)
#        DLL    the user's BRGlide.dll (default reference/brally/orig/BRGlide.dll)
#        IMAGE  embed (default) | runtime: the lifted data's bytes are read at
#               start-up from the CD root's BRGlide.dll instead of compiled in
#               (datalift.py --runtime-image; what the release builder ships)
#        CC     a compiler targeting Windows (x86_64-w64-mingw32) builds
#               brally64.exe: host/win32 replaces host/posix, LDCXX links
#               (default x86_64-w64-mingw32-g++); one targeting Linux
#               (ports/brally/tools/linuxcc.sh) builds the Linux executable,
#               linked by the same driver as C++, libstdc++ in it
#        WARN / LDFLAGS64  extra compile / link flags (an ASan build: WARN="-fsanitize=address -fsanitize-recover=address" LDFLAGS64=-fsanitize=address OUT=build/brally/null-asan)
set -e
cd "$(dirname "$0")/../.."
HOST=${HOST:-null}
RENDER=${RENDER:-null}
OUT=${OUT:-build/brally/$HOST-$RENDER}
case "$OUT" in build/*) ;; *) echo "link64: OUT must be under build/ (got $OUT)" >&2; exit 2;; esac
export OUT
CC=${CC:-clang}
P=ports/brally/platform
PFLAGS="-O2 ${GFLAG:--g} -std=gnu11 -Wall -Wno-unused-function -ffp-contract=off -I$P/include -I$P/host -I$P/render -I$P/common"
case "$($CC -dumpmachine 2>/dev/null)" in *mingw*|*windows*) PFLAGS="$PFLAGS -Ddllimport=";; esac
mkdir -p $OUT/plat

ports/brally/build64.sh
if grep -q '^FAIL' $OUT/compile.txt; then
  grep '^FAIL' $OUT/compile.txt >&2
  echo "link64: core TUs failed to compile; not linking" >&2
  exit 1
fi
# the verified build's placement (which function owns each original address),
# made once from tools/brally's image build
PY=.venv/bin/python; [ -x $PY ] || PY=python3       # the image build reads code with capstone
[ -f build/brally/placement/placement.csv ] || $PY ports/brally/tools/placement.py >/dev/null
python3 ports/brally/tools/datalift.py ${DLL:+--dll "$DLL"} $([ "${IMAGE:-embed}" = runtime ] && echo --runtime-image) >/dev/null
ports/brally/build64.sh $OUT/gen/br_data.c >/dev/null
# the script commands that read the game (core types, so core flags)
ports/brally/build64.sh ports/brally/platform/common/script_game.c | grep -v "^OK" >&2 || true

SRCS="$P/common/main.c $P/common/crt.c $P/common/br_os.c $P/common/br_os_window.c \
      $P/common/win_rsrc.c $P/common/br_in.c $P/common/br_snd.c $P/common/audio.c $P/common/br_net.c $P/common/peersync.c $P/common/script.c $P/common/ear.c $P/common/cdaudio.c $P/common/br_gfx.c $P/common/data_image.c \
      $P/render/$RENDER/brr_$RENDER.* $P/render/brr_png.c"
# the OS layer under the host: Windows or POSIX
LINUX=
case "$($CC -dumpmachine 2>/dev/null)" in
  *mingw*|*windows*) OSHOST=$P/host/win32/host_win32.c; EXE=.exe
                     LDCXX=${LDCXX:-x86_64-w64-mingw32-g++}; OSLIBS="-static -lws2_32";;
  *linux*)           OSHOST=$P/host/posix/host_posix.c; EXE=; LINUX=1
                     LDCXX=${LDCXX:-$CC --driver-mode=g++}
                     OSLIBS="-static-libstdc++ -static-libgcc -lpthread -ldl -lm -lrt";;
  *)                 OSHOST=$P/host/posix/host_posix.c; EXE=; LDCXX=${LDCXX:-clang++}; OSLIBS=;;
esac
if [ "$RENDER" = vulkan ] && [ -n "$LINUX" ]; then
  VKLIBS=-lvulkan                                 # the sysroot's headers and loader (libvulkan.so.1)
elif [ "$RENDER" = vulkan ]; then
  VK=${VULKAN_SDK:-$(brew --prefix 2>/dev/null)}
  PFLAGS="$PFLAGS -I$VK/include"
  VKLIBS="-L$VK/lib -lvulkan"
  if [ -n "$EXE" ]; then
    # Windows: link against vulkan-1.dll through an import library made
    # from the functions the renderer calls (no Vulkan SDK needed to build)
    { echo "LIBRARY vulkan-1.dll"; echo "EXPORTS"
      grep -o 'vk[A-Z][A-Za-z0-9]*(' $P/render/vulkan/brr_vulkan.c | tr -d '(' | sort -u; } > $OUT/vulkan-1.def
    x86_64-w64-mingw32-dlltool -d $OUT/vulkan-1.def -l $OUT/libvulkan-1.a
    VKLIBS="-L$OUT -lvulkan-1"
  fi
fi
# the frame's record, which the Metal, OpenGL and Direct3D backends draw from
case "$RENDER" in metal|gl|d3d) SRCS="$SRCS $P/render/brr_rec.c";; esac
if [ "$RENDER" = d3d ]; then
  [ -n "$EXE" ] || { echo "link64: RENDER=d3d needs a Windows compiler" >&2; exit 2; }
  # the two backends behind brr_d3d.c, and what they share; the ones that talk
  # to Direct3D built with the system's headers as the OS layer is
  D3DOS="$P/render/d3d/brr_d3d12.c $P/render/d3d/brr_d3d11.c $P/render/d3d/d3d_common.c"
  SRCS="$SRCS $D3DOS"
  D3DLIBS="-ld3d11 -ldxgi"                     # (d3d12.dll and d3dcompiler_47.dll: loaded at run time)
fi
if [ "$RENDER" = gl ]; then
  # the context (WGL, CGL), built with the system's headers as the OS layer is
  SRCS="$SRCS $P/render/gl/gl_ctx.c"
  if [ -n "$EXE" ]; then GLLIBS="-lopengl32 -lgdi32"; elif [ -n "$LINUX" ]; then GLLIBS=; else GLLIBS="-framework OpenGL"; fi
fi
case "$HOST" in
  null)  SRCS="$SRCS $OSHOST $P/host/null/host_null.c"
         # Metal without a window: frames drawn offscreen (shots, measurements)
         [ "$RENDER" = metal ] && LIBS="-framework Metal -framework QuartzCore -framework ImageIO -framework CoreGraphics -framework Foundation";;
  windows) TW=tools/toolchains/windows
           [ -f $TW/sdl3/lib/libSDL3.a ] || { echo "link64: no SDL 3 for the controllers (tools/toolchains/windows/setup.sh)" >&2; exit 2; }
           SRCS="$SRCS $OSHOST $P/host/windows/host_windows.c $P/host/sdl/sdl_pads.c"
           HOSTFLAGS="-I$P/host/sdl -I$TW/sdl3/include"
           LIBS="-lgdi32 -luser32 -lshell32 -lole32 -luuid -lmfplat -lmfreadwrite -lmfuuid -mwindows \
                 $TW/sdl3/lib/libSDL3.a -lkernel32 -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 -lversion -luuid -ladvapi32 -lsetupapi -lshell32 -ldinput8";;
  linux) [ -n "$LINUX" ] || { echo "link64: HOST=linux needs CC=ports/brally/tools/linuxcc.sh" >&2; exit 2; }
         TL=tools/toolchains/linux; SL=$TL/sysroot/usr/lib/x86_64-linux-gnu
         [ -f $TL/sdl3/lib/libSDL3.a ] || { echo "link64: no SDL 3 (tools/toolchains/linux/setup.sh)" >&2; exit 2; }
         SRCS="$SRCS $OSHOST $P/host/linux/host_linux.c $P/host/sdl/sdl_pads.c"
         HOSTFLAGS="-I$P/host/sdl -I$TL/sdl3/include"
         case "$RENDER" in vulkan) HOSTFLAGS="$HOSTFLAGS -DHOST_LINUX_VULKAN";; gl) HOSTFLAGS="$HOSTFLAGS -DHOST_LINUX_GL";; esac
         LIBS="$TL/sdl3/lib/libSDL3.a $SL/libFLAC.a $SL/libogg.a";;
  lib)   SRCS="$SRCS $OSHOST";;                  # the app's own
  macos) SRCS="$SRCS $OSHOST $P/host/macos/host_macos.m"
         LIBS="-framework Cocoa -framework Metal -framework QuartzCore -framework ImageIO -framework AudioToolbox -framework GameController -framework CoreHaptics";;
esac
OBJS=""
for s in $SRCS; do
  o=$OUT/plat/$(basename "$s").o
  case "$s" in *.m) X="-x objective-c -fobjc-arc";; *) X="";; esac
  [ "$HOST" = lib ] && [ "$s" = $P/common/main.c ] && X=-Dmain=br_main   # the app owns main()
  if [ "$s" = "$OSHOST" ] || [ "$s" = "$P/host/windows/host_windows.c" ] || [ "$s" = "$P/host/linux/host_linux.c" ] ||
     [ "$s" = "$P/host/sdl/sdl_pads.c" ] || [ "$s" = "$P/render/gl/gl_ctx.c" ]; then
    # the OS layer sees the real system headers, not the game's Win32 surface
    $CC -O2 ${GFLAG:--g} -std=gnu11 -Wall -I$P/host $HOSTFLAGS -c "$s" -o "$o"
  elif case " $D3DOS " in *" $s "*) true;; *) false;; esac; then
    $CC -O2 ${GFLAG:--g} -std=gnu11 -Wall -Wno-unused-function -I$P/host -I$P/render -c "$s" -o "$o"
  else
    $CC $PFLAGS $X -c "$s" -o "$o"
  fi
  OBJS="$OBJS $o"
done
if [ -n "$EXE" ] && [ "$HOST" != lib ]; then   # Windows: name, version and manifest
  ports/brally/platform/host/windows/game_rc.sh "Boss Rally" "Boss Rally.exe" $OUT/plat/game.res.o
  OBJS="$OBJS $OUT/plat/game.res.o"
fi
if [ "$HOST" = lib ]; then
  rm -f $OUT/libbrally.a
  # the target's own archiver (the system one cannot index Windows objects)
  # (the Mac's own ar indexes Mach-O only; mingw-w64's reads ELF too)
  case "$EXE$LINUX" in .exe|1) AR=${AR:-x86_64-w64-mingw32-ar};; *) AR=${AR:-ar};; esac
  $AR rcs $OUT/libbrally.a $OUT/obj/*.o $OBJS
  echo "archived $OUT/libbrally.a (host $HOST, renderer $RENDER)"
  exit 0
fi
$LDCXX ${LDFLAGS64} -o $OUT/brally64$EXE $OUT/obj/*.o $OBJS $LIBS $VKLIBS $GLLIBS $D3DLIBS $OSLIBS
echo "linked $OUT/brally64$EXE (host $HOST, renderer $RENDER)"
