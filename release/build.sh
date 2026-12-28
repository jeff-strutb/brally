#!/bin/sh
# release/build.sh: the games as players download them: finished programs, none
# of the originals' data in them. The first launch asks for the player's own
# copies and makes the data folder from them (ports/setup).
#
#   release/build.sh [macos] [windows] [linux] [ios] [android]   (none named: all)
#
# in build/release/dist/VERSION, NAME being Boss-Rally, Top-Gear-Rally or
# Top-Gear-Rally-Remastered:
#   NAME-VERSION-macOS.zip           NAME.app, universal
#   NAME-VERSION-Windows.zip         a folder: NAME.exe and bin\ (x64)
#   NAME-VERSION-Linux-x86_64.tar.gz, -Linux-arm64.tar.gz     a folder: NAME and bin/
#   Top-Gear-Rally-Remastered-VERSION-iOS.ipa
#   Top-Gear-Rally-Remastered-VERSION-Android-arm64.apk, -Android-x86_64.apk
#
# On a computer NAME is a small program (ports/setup/mac, win, linux) that
# starts the game beside it, or sets it up first. The folder in each download
# has no version in its name and no data folder in it: a new version unpacked
# over an old one keeps its data, and one unpacked elsewhere brings it over
# (ports/setup/core/rb.h rb_take_data).
#
# The games are built with IMAGE=runtime (ports/brally) and ROMDATA=file
# (ports/tgrally, once for each cartridge). check_payload.py proves there is no
# game data in anything here. VERSION is release/version.py's unless set; with
# the commit it is the stamp by which a game knows data another build converted.
#
# REUSE=1 packages the computers' games as the last run built them.
#
# Signing, each by what is in the environment:
#   MAC_IDENTITY     the Developer ID the Mac apps are signed with, hardened runtime
#                    (default below: by its hash, for a revoked one may have the same
#                    name; "-": not Apple's, for this Mac alone)
#   NOTARIZE=1       the Mac apps are notarized and stapled, sent to Apple with the account Xcode is
#                    signed in to (Xcode, Settings, Accounts); without it they are not, and
#                    macOS stops the player
#   (the .ipa is not signed: an iPhone runs only an app signed for that iPhone, which the
#                    player's own tool does)
#   ANDROID_KEYSTORE, ANDROID_KEY_ALIAS, ANDROID_KEYSTORE_PASS
#                    the .apks' key (ports/remastered/android/package.sh). Default: the one Strut B's
#                    games share, ~/dkr-android.keystore, its password from the keychain
#                    (ANDROID_KEY_ITEM, dkr-android-key); without one they are unsigned, and
#                    Android installs none. It must be the same for every release: Android
#                    updates an app only with the key it had
#
# Needs what the ports build with: Xcode's clang, the iOS SDK and xcodegen;
# mingw-w64 and tools/toolchains/windows/setup.sh for Windows;
# tools/toolchains/linux/setup.sh x86_64 arm64 with Homebrew's lld and llvm for
# Linux (LINUX_CPUS="x86_64 arm64" says which); the Android SDK, its NDK and
# tools/toolchains/android/setup.sh; and the dumps under reference/.
set -e
cd "$(dirname "$0")/.."
[ $# -gt 0 ] || set -- macos windows linux ios android
for a in "$@"; do
    case $a in macos|windows|linux|ios|android) ;; *) echo "build.sh: macos, windows, linux, ios or android (got $a)" >&2; exit 2;; esac
done
ALL="$*"
want() { case " $ALL " in *" $1 "*) return 0;; esac; return 1; }
PY=.venv/bin/python
[ -x $PY ] || PY=python3
VERSION=${VERSION:-$($PY release/version.py)}
STAMP=${STAMP:-$VERSION-$(git rev-parse --short HEAD)$([ -z "$(git status --porcelain -- ports release)" ] || date +-%Y%m%d%H%M%S)}
export VERSION STAMP
MAC_IDENTITY=${MAC_IDENTITY:-E9985B2397FCF7554ACB8A8EC73B3F4F292C92B1}      # Developer ID Application: Strut B, LLC
B=build/release
DIST=$B/dist/$VERSION
WINCC=$PWD/ports/brally/tools/wincc.sh
LINUX_CPUS=${LINUX_CPUS:-x86_64 arm64}
mkdir -p $DIST
echo "release $VERSION ($STAMP)"
IMAGE=runtime ROMDATA=file
export IMAGE ROMDATA

GAMES="0 1 2"                       # rb.h: RB_BOSS_RALLY, RB_TOP_GEAR_RALLY, RB_REMASTERED
name() { case $1 in 0) echo "Boss Rally";; 1) echo "Top Gear Rally";; 2) echo "Top Gear Rally Remastered";; esac; }
file() { name $1 | tr ' ' -; }
id_of() { case $1 in 0) echo com.strutb.bossrally64;; 1) echo com.strutb.tgrally;; 2) echo com.strutb.tgrally-remastered;; esac; }
exes() { case $1 in 0) echo brally64;; 1) echo tgrally tgrally-eur tgrally-jpn;; 2) echo remastered;; esac; }
# the setup's program for a game: its defines
defs() { printf '%s' "-DRB_GAME=$1 -DRB_STAMP=\"$STAMP\""; }

# the ports' builds: only what matters of what they print, and a failure is one
quiet() {   # quiet LOG COMMAND...
    log=$B/$1.log; shift
    if ! "$@" > $log 2>&1; then
        tail -30 $log >&2
        echo "build.sh: failed: $* (all of it: $log)" >&2
        exit 1
    fi
    grep -E "FAIL|^linked|^built|^packaged" $log || true
}
# games SUFFIX HOST RENDER: the five, in $B/{brally,tgrally,tgrally-eur,tgrally-jpn,remastered}-SUFFIX
games() {
    [ -z "$REUSE" ] || return 0
    quiet brally-$1 env OUT=$B/brally-$1 HOST=$2 RENDER=$3 GFLAG=-g0 ports/brally/link64.sh
    for G in usa eur jpn; do
        X=; [ $G = usa ] || X=-$G
        quiet tgrally$X-$1 env TGR_REGION=$G OUT=$B/tgrally$X-$1 HOST=$2 RENDER=$3 GFLAG=-g0 ports/tgrally/link.sh
    done
    quiet remastered-$1 env OUT=$B/remastered-$1 HOST=$2 RENDER=$3 GFLAG=-g0 ports/remastered/link.sh
}
# where games left one: built SUFFIX EXE [.exe]
built() { case $2 in tgrally*) echo $B/$2-$1/tgrally$3;; brally64) echo $B/brally-$1/brally64$3;; *) echo $B/remastered-$1/remastered$3;; esac; }
# x86-64 game code must not assume 16-byte alignment of the original's data
aligned() {
    $PY release/check_alignment.py $B/brally-$1/obj $B/tgrally-$1/obj $B/tgrally-eur-$1/obj $B/tgrally-jpn-$1/obj \
        $B/remastered-$1/tree/build/lib/brally/obj $B/remastered-$1/tree/build/lib/tgrally/obj
}

# the Android key, and its password from the keychain
if want android; then
    [ -n "$ANDROID_KEYSTORE" ] || [ ! -f "$HOME/dkr-android.keystore" ] || ANDROID_KEYSTORE=$HOME/dkr-android.keystore
    if [ -n "$ANDROID_KEYSTORE" ]; then
        ANDROID_KEYSTORE_PASS=${ANDROID_KEYSTORE_PASS:-$(security find-generic-password -a release -s "${ANDROID_KEY_ITEM:-dkr-android-key}" -w)}
        export ANDROID_KEYSTORE ANDROID_KEYSTORE_PASS
        keytool -list -keystore "$ANDROID_KEYSTORE" -storepass:env ANDROID_KEYSTORE_PASS -alias "${ANDROID_KEY_ALIAS:-release}" >/dev/null 2>&1 ||
            { echo "build.sh: $ANDROID_KEYSTORE does not open with its password" >&2; exit 1; }
    fi
fi

# game $1's app sent to Apple's notary service and fetched back with its ticket, into
# notary/$1/NAME.app: as an archive Xcode would make, which it sends with the Apple account it
# is signed in to, so no password or key is kept for this
notarize() {
    N=$(name $1)
    AR="$B/notary/$1.xcarchive"
    mkdir -p "$AR/Products/Applications"
    ditto "$B/mac/$N.app" "$AR/Products/Applications/$N.app"
    TEAM=$(codesign -dvv "$B/mac/$N.app" 2>&1 | sed -n 's/^TeamIdentifier=//p')
    cat > "$AR/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>ApplicationProperties</key><dict>
<key>ApplicationPath</key><string>Applications/$N.app</string>
<key>CFBundleIdentifier</key><string>$(id_of $1)</string>
<key>CFBundleShortVersionString</key><string>$VERSION</string>
<key>CFBundleVersion</key><string>$VERSION</string>
<key>Team</key><string>$TEAM</string>
</dict>
<key>ArchiveVersion</key><integer>2</integer>
<key>CreationDate</key><date>$(date -u +%Y-%m-%dT%H:%M:%SZ)</date>
<key>Name</key><string>$N</string>
<key>SchemeName</key><string>$N</string>
</dict></plist>
EOF
    cat > $B/notary/$1.plist <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>method</key><string>developer-id</string>
<key>destination</key><string>upload</string>
<key>teamID</key><string>$TEAM</string>
<key>signingStyle</key><string>manual</string>
<key>signingCertificate</key><string>$MAC_IDENTITY</string>
</dict></plist>
EOF
    xcodebuild -exportArchive -archivePath "$AR" -exportOptionsPlist $B/notary/$1.plist -exportPath $B/notary/$1-sent || return 1
    for n in $(seq 1 60); do          # (usually a minute; fails until Apple has answered)
        xcodebuild -exportNotarizedApp -archivePath "$AR" -exportPath $B/notary/$1 && return 0
        sleep 10
    done
    return 1
}

# ---- the Mac ------------------------------------------------------------------------------------
if want macos; then
for A in arm64 x86_64; do
    (MACOSX_DEPLOYMENT_TARGET=12.0 CC="clang -arch $A" LDCXX="clang++ -arch $A" LDFLAGS_TGR="-arch $A"
     export MACOSX_DEPLOYMENT_TARGET CC LDCXX LDFLAGS_TGR
     games macos-$A macos metal)
done
aligned macos-x86_64
rm -rf build/release/AppIcon.iconset build/release/mac
IS=$B/AppIcon.iconset
mkdir -p $IS $B/mac
for s in 16 32 128 256 512; do
    sips -z $s $s ports/remastered/icon.png --out $IS/icon_${s}x${s}.png >/dev/null
    sips -z $((s * 2)) $((s * 2)) ports/remastered/icon.png --out $IS/icon_${s}x${s}@2x.png >/dev/null
done
iconutil -c icns $IS -o $B/AppIcon.icns
SIGN="--force --sign $MAC_IDENTITY"
[ "$MAC_IDENTITY" = - ] || SIGN="$SIGN --options runtime --timestamp"
for g in $GAMES; do
    N=$(name $g)
    APP="$B/mac/$N.app"
    mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
    clang -arch arm64 -arch x86_64 -mmacosx-version-min=12.0 -O2 -Wall -fobjc-arc $(defs $g) -Iports/setup/core \
        ports/setup/core/*.c ports/setup/mac/setup.m -framework Cocoa -o "$APP/Contents/MacOS/$N"
    ID=$(id_of $g)
    sed -e "s/@VERSION@/$VERSION/g" -e "s/@NAME@/$N/g" -e "s/@ID@/$ID/g" ports/setup/mac/Info.plist > "$APP/Contents/Info.plist"
    printf 'APPL????' > "$APP/Contents/PkgInfo"
    if [ $g = 2 ]; then
        cp $B/AppIcon.icns "$APP/Contents/Resources/"
    else
        plutil -remove CFBundleIconFile "$APP/Contents/Info.plist"        # (Boss Rally's is its disc's: host_macos.m)
        plutil -remove NSLocalNetworkUsageDescription "$APP/Contents/Info.plist"
    fi
    for x in $(exes $g); do
        lipo -create "$(built macos-arm64 $x)" "$(built macos-x86_64 $x)" -output "$APP/Contents/MacOS/$x"
        strip -S "$APP/Contents/MacOS/$x"
        $PY release/check_payload.py "$APP/Contents/MacOS/$x"
        codesign $SIGN --identifier $ID.$x "$APP/Contents/MacOS/$x"
    done
    codesign $SIGN "$APP"
    codesign --verify --deep --strict "$APP"
    ditto -c -k --keepParent "$APP" $DIST/$(file $g)-$VERSION-macOS.zip
done
if [ -n "$NOTARIZE" ]; then
    rm -rf build/release/notary && mkdir -p $B/notary
    for g in $GAMES; do notarize $g > $B/notary/$g.log 2>&1 & done
    wait
    for g in $GAMES; do
        APP="$B/notary/$g/$(name $g).app"
        { codesign --verify --deep --strict "$APP" && xcrun stapler validate -q "$APP"; } || { cat $B/notary/$g.log >&2; exit 1; }
        rm "$DIST/$(file $g)-$VERSION-macOS.zip"
        ditto -c -k --keepParent "$APP" $DIST/$(file $g)-$VERSION-macOS.zip
    done
    echo "notarized"
else
    echo "build.sh: the Mac apps are not notarized (no NOTARIZE=1)" >&2
fi
fi

# ---- Windows ------------------------------------------------------------------------------------
# drawn with Direct3D: 12 where the PC has it, else 11 (each game picks when it starts: render/d3d)
if want windows; then
tools/toolchains/windows/setup.sh
(CC=$WINCC; export CC; games windows windows d3d)
aligned windows
rm -rf build/release/win
mkdir -p $B/win
cp $B/remastered-windows/icon.ico $B/win/icon.ico
for g in $GAMES; do
    N=$(name $g)
    W=$B/win/obj$g
    D="$B/win/$N"
    mkdir -p "$W" "$D/bin"
    cat > $W/setup_rc.h <<EOF
#define RB_VER_MAJOR ${VERSION%%.*}
#define RB_VER_MINOR $(echo "${VERSION#*.}" | sed 's/^0*\([0-9]\)/\1/')
#define RB_VERSION_STR "$VERSION"
#define RB_NAME "$N"
$([ $g != 2 ] || echo '#define RB_ICON "icon.ico"')
EOF
    x86_64-w64-mingw32-windres -I$W -I$B/win -Iports/setup/win ports/setup/win/setup.rc -O coff -o $W/setup.res.o
    OBJS=
    for s in ports/setup/core/*.c ports/setup/win/setup.c; do
        o=$W/$(basename $(dirname $s))-$(basename $s .c).o
        $WINCC -O2 -Wall -DUNICODE -D_UNICODE $(defs $g) -Iports/setup/core -c $s -o $o
        OBJS="$OBJS $o"
    done
    x86_64-w64-mingw32-gcc -municode -mwindows -static -s -o "$D/$N.exe" $OBJS $W/setup.res.o -lcomctl32 -lole32 -lshell32 -luuid
    for x in $(exes $g); do
        x86_64-w64-mingw32-strip -o "$D/bin/$x.exe" "$(built windows $x .exe)"
    done
    [ $g != 2 ] || cp $B/win/icon.ico "$D/bin/"
    $PY release/check_payload.py "$D/$N.exe" "$D"/bin/*.exe
    (cd $B/win && zip -qrX -FS "../dist/$VERSION/$(file $g)-$VERSION-Windows.zip" "$N")
done
fi

# ---- Linux --------------------------------------------------------------------------------------
# for each processor, the games drawn with Vulkan and with OpenGL (-gl), SDL 3 in each (x86-64: the
# Steam Runtime's glibc 2.31, any Linux from 2020 on, the Steam Deck among them; ARM: Ubuntu 22.04's,
# 2.35); NAME picks (ports/setup/linux/launch.c). The setup's window is GTK 3, the system's: its headers
# are the same on either processor, and for ARM its libraries become stubs, the names in them and no
# code, which is all a link reads
if want linux; then
LCC=$PWD/ports/brally/tools/linuxcc.sh
LSTRIP=$(brew --prefix llvm 2>/dev/null)/bin/llvm-strip
[ -x "$LSTRIP" ] || { echo "build.sh: no llvm-strip (brew install llvm)" >&2; exit 1; }
tools/toolchains/linux/setup.sh $LINUX_CPUS
rm -rf build/release/linux
SR=$PWD/tools/toolchains/linux/sysroot
GTK=$(PKG_CONFIG_SYSROOT_DIR=$SR PKG_CONFIG_LIBDIR=$SR/usr/lib/x86_64-linux-gnu/pkgconfig:$SR/usr/share/pkgconfig \
      pkg-config --cflags gtk+-3.0 | sed "s|-I$SR/usr/include ||")     # (the C library's are each sysroot's own)
GTK_LIBS="gtk-3 gdk-3 pango-1.0 gdk_pixbuf-2.0 gio-2.0 gobject-2.0 glib-2.0"
for CPU in $LINUX_CPUS; do
    LINUX_ARCH=$CPU; export LINUX_ARCH    # (linuxcc.sh's)
    for R in vulkan gl; do
        (CC=$LCC; export CC; games linux-$CPU-$R linux $R)
    done
    [ $CPU != x86_64 ] || aligned linux-x86_64-vulkan
    LIBS=$SR/usr/lib/x86_64-linux-gnu
    if [ $CPU = arm64 ]; then
        LIBS=$B/linux/stubs
        mkdir -p $LIBS
        IFS_TOOL=$(dirname "$LSTRIP")/llvm-ifs
        for l in $GTK_LIBS; do
            "$IFS_TOOL" --input-format=ELF --strip-ifs-target --output-ifs=$LIBS/lib$l.ifs $SR/usr/lib/x86_64-linux-gnu/lib$l.so
            "$IFS_TOOL" --input-format=IFS --arch=AArch64 --bitwidth=64 --endianness=little \
                --output-elf=$LIBS/lib$l.so $LIBS/lib$l.ifs
        done
    fi
    for g in $GAMES; do
        N=$(name $g)
        D="$B/linux/$CPU/$N"
        mkdir -p "$D/bin"
        $LCC -O2 -Wall $(defs $g) -Iports/setup/core ports/setup/core/*.c ports/setup/linux/where.c \
            ports/setup/linux/launch.c -lpthread -ldl -lm -o "$D/$N"
        $LCC -O2 -Wall $(defs $g) -Iports/setup/core $GTK ports/setup/core/*.c ports/setup/linux/where.c \
            ports/setup/linux/setup.c -L$LIBS -Wl,--as-needed $(printf ' -l%s' $GTK_LIBS) -lpthread -ldl -lm -o "$D/bin/setup"
        for x in $(exes $g); do
            $LSTRIP -o "$D/bin/$x" "$(built linux-$CPU-vulkan $x)"
            $LSTRIP -o "$D/bin/$x-gl" "$(built linux-$CPU-gl $x)"
        done
        $LSTRIP "$D/$N" "$D/bin/setup"
        chmod 755 "$D/$N" "$D"/bin/*
        $PY release/check_payload.py "$D/$N" "$D"/bin/*
        [ $g != 2 ] || cp ports/remastered/icon.png "$D/bin/"
        COPYFILE_DISABLE=1 tar -C $B/linux/$CPU --uid 0 --gid 0 -czf $DIST/$(file $g)-$VERSION-Linux-$CPU.tar.gz "$N"
    done
done
unset LINUX_ARCH
fi

# ---- the phones: Remastered ---------------------------------------------------------------------
# They convert the cartridges' data in one run, which needs the list of where its pointers are
# (sites.py): from the data a build for this Mac makes of the same cartridges
if want ios || want android; then
SITES=$PWD/$B/sites
export SITES
mkdir -p $SITES
quiet remastered-null env OUT=$B/remastered-null HOST=null RENDER=null GFLAG=-g0 ports/remastered/link.sh
clang -O2 -Wall -Iports/setup/core -Iports/setup/cli ports/setup/core/*.c ports/setup/cli/*.c -o $B/rally-setup
quiet sites $B/rally-setup --game remastered --data $PWD/$B/sites-data --exe $PWD/$B/remastered-null/remastered --stamp "$STAMP" \
    --bin reference/brally/BossRally.BIN --cue reference/brally/BossRally.cue \
    --rom "reference/tgrally/Top Gear Rally (USA).z64" --rom-jpn "reference/tgrally/Top Gear Rally (Japan).z64"
$PY release/sites.py $B/sites-data/tgrdata.bin $SITES/usa.sites
$PY release/sites.py $B/sites-data/tgrdata-jpn.bin $SITES/jpn.sites
fi
if want ios; then
    quiet ios ports/remastered/ios/build.sh --release
    cp "build/remastered/ios-release/Top Gear Rally Remastered.ipa" $DIST/$(file 2)-$VERSION-iOS.ipa
    $PY release/check_payload.py $DIST/$(file 2)-$VERSION-iOS.ipa
fi
if want android; then
    tools/toolchains/android/setup.sh
    # (Android takes no build over a newer one: the number it compares grows with VERSION)
    VERSION_CODE=$((${VERSION%%.*} * 10000 + $(echo "${VERSION#*.}" | sed 's/^0*\([0-9]\)/\1/')))
    export VERSION_CODE
    [ -n "$ANDROID_KEYSTORE" ] || echo "build.sh: the .apks are not signed (no ANDROID_KEYSTORE): Android installs neither" >&2
    for A in arm64 x86_64; do
        ABI=$A; [ $A = arm64 ] && ABI=arm64-v8a
        quiet android-$A ports/remastered/android/package.sh --release --arch $A
        cp build/remastered/android-$ABI/release.apk $DIST/$(file 2)-$VERSION-Android-$A.apk
        $PY release/check_payload.py $DIST/$(file 2)-$VERSION-Android-$A.apk
    done
fi
ls -la $DIST
