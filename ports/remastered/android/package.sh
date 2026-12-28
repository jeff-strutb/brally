#!/bin/sh
# package.sh: "Top Gear Rally Remastered" for Android phones and tablets (Android 8.0 or later,
# Vulkan): an .apk for one processor, 64-bit ARM or x86-64.
#   the games:  ports/remastered/link.sh, HOST=android: one library with SDL 3 inside
#   the data:   the cartridges', converted by a build for this machine (HOST=null, which writes
#               tgrdata.bin and tgrdata-jpn.bin); Boss Rally's disc, from the tree's
#               reference/brally/data/disc; and its CD audio, FLAC (ports/remastered/music.sh)
#   the app:    the activity in java/ over SDL's own, the icon from ports/remastered/icon.png
#
# Android installs only what is signed, and a newer build over an older one only with the same
# key. A key is made once, in build/remastered/android-debug.keystore, and used from then on: keep
# that file, or the saves go with the app when it is installed anew.
#
#   build/remastered/android-ABI/Top Gear Rally Remastered.apk
#       adb install -r "build/remastered/android-arm64-v8a/Top Gear Rally Remastered.apk"
#
# Usage: ports/remastered/android/package.sh [--arch arm64|x86_64] [--bin FILE] [--debuggable] [--no-build]
#        STAMP=S SITES=DIR ports/remastered/android/package.sh --release [--arch arm64|x86_64] [--no-build]
#   --arch A       the processor: arm64 (default) or x86_64
#   --release      the app as it is given out (release/build.sh): none of the games' data in it,
#                  which its first launch makes from the player's own copies (SetupActivity.java).
#                  STAMP names this build, and SITES holds usa.sites and jpn.sites (release/sites.py).
#                  Its package is com.strutb.tgrally.remastered, beside any built by its player.
#                  Signed with ANDROID_KEYSTORE's key (alias ANDROID_KEY_ALIAS, or release), whose
#                  password apksigner asks for unless it is in ANDROID_KEYSTORE_PASS; with no
#                  ANDROID_KEYSTORE it is left unsigned (build/remastered/android-ABI/release.apk)
#   --bin FILE     Boss Rally's disc image, for its CD audio (music.sh)
#   --debuggable   for tests: the program's arguments and environment can be given when it is
#                  started (GameActivity.java), and adb run-as reaches its folder
#   --no-build     package what link.sh built last
#   VERSION=1.0    the version the app says it is, and VERSION_CODE=1 its number, which must not be
#                  lower than the installed one's
#   ANDROID_HOME   the SDK: build-tools and a platform, 35 or later, and its NDK. No other tool
#                  than those, a JDK and SDL 3 (tools/toolchains/android/setup.sh) is used
set -e
cd "$(dirname "$0")/../../.."
A=ports/remastered/android
BUILD=1
ARCH=arm64
RELEASE=
DEBUG=
BIN=reference/brally/BossRally.BIN
while [ $# -gt 0 ]; do
    case $1 in
        --arch) ARCH=${2:?package: --arch names no processor}; shift 2 ;;
        --bin) BIN=${2:?package: --bin names no file}; shift 2 ;;
        --release) RELEASE=1; shift ;;
        --debuggable) DEBUG=--debug-mode; shift ;;
        --no-build) BUILD=0; shift ;;
        *) echo "package: unknown argument $1" >&2; exit 2 ;;
    esac
done
fail() { echo "package: $1" >&2; exit 1; }
case $ARCH in
    arm64) ABI=arm64-v8a ;;
    x86_64) ABI=x86_64 ;;
    *) echo "package: --arch is arm64 or x86_64 (got $ARCH)" >&2; exit 2 ;;
esac

SDK=${ANDROID_HOME:-$HOME/Library/Android/sdk}
[ -d "$SDK" ] || SDK=$HOME/Android/Sdk
newest() { ls -d "$1"* 2>/dev/null | sort -V | tail -1; }
BT=$(newest "$SDK/build-tools/")
JAR=$(newest "$SDK/platforms/android-")/android.jar
[ -x "$BT/aapt2" ] || fail "no build-tools in $SDK (set ANDROID_HOME)"
[ -f "$JAR" ] || fail "no platform in $SDK/platforms"
for t in javac zip; do command -v $t >/dev/null || fail "no $t"; done
SDLJAVA=tools/toolchains/android/sdl3-java
[ -d $SDLJAVA/org ] || fail "no SDL 3 (tools/toolchains/android/setup.sh)"

OUT=build/remastered/android-$ABI
LIB=libremastered.so
ANDROID_ABI=$ABI; export ANDROID_ABI
CC=$(pwd)/ports/brally/tools/androidcc.sh; export CC
if [ $BUILD = 1 ]; then
    OUT=$OUT HOST=android RENDER=vulkan IMAGE=runtime ROMDATA=file GFLAG=-g0 ports/remastered/link.sh
fi
[ -f $OUT/remastered.so ] || fail "no build at $OUT/remastered.so"

W=$OUT/apk
rm -rf "$W"
mkdir -p "$W/root/lib/$ABI" "$W/classes" "$W/res/drawable-nodpi"

# ---- the program, without the names of the games' functions
"$($CC -print-prog-name=llvm-strip)" -o "$W/root/lib/$ABI/$LIB" $OUT/remastered.so

# ---- the activity: SDL's own and the game's
find $SDLJAVA $A/java -name '*.java' > "$W/java.txt"
javac -nowarn -Xlint:-options --release 17 -g:lines,source -classpath "$JAR" -d "$W/classes" "@$W/java.txt" 2> "$W/javac.log" ||
    { cat "$W/javac.log" >&2; exit 1; }
find "$W/classes" -name '*.class' > "$W/classes.txt"
"$BT/d8" --release --min-api 26 --lib "$JAR" --output "$W/root" "@$W/classes.txt"

# ---- the icon, the names and the manifest
cp -R $A/res/. "$W/res/"
if command -v sips >/dev/null; then
    sips -s format png -z 432 432 ports/remastered/icon.png --out "$W/res/drawable-nodpi/icon_picture.png" >/dev/null
else
    cp ports/remastered/icon.png "$W/res/drawable-nodpi/icon_picture.png"
fi
"$BT/aapt2" compile --dir "$W/res" -o "$W/res.zip"
RENAME=
[ -z "$RELEASE" ] || RENAME="--rename-manifest-package com.strutb.tgrally.remastered"
"$BT/aapt2" link $RENAME -o "$W/base.apk" -I "$JAR" --manifest $A/AndroidManifest.xml $DEBUG \
    --min-sdk-version 26 --target-sdk-version 35 --version-code "${VERSION_CODE:-1}" --version-name "${VERSION:-1.0}" \
    "$W/res.zip"

# ---- the package: the program in it as it is, on a page's edge, to be run from there
(cd "$W/root" && zip -q -X ../base.apk classes*.dex && zip -q -X -0 ../base.apk lib/$ABI/$LIB)
if [ -n "$RELEASE" ]; then
    mkdir -p "$W/root/assets"
    echo "${STAMP:?package: --release needs STAMP}" > "$W/root/assets/stamp.txt"
    cp "${SITES:?package: --release needs SITES}/usa.sites" "$SITES/jpn.sites" "$W/root/assets/"
    (cd "$W/root" && zip -q -X -r ../base.apk assets)
    "$BT/zipalign" -f -P 16 4 "$W/base.apk" $OUT/release.apk
    rm -rf "$W"
    if [ -n "$ANDROID_KEYSTORE" ]; then
        PASS=
        [ -z "$ANDROID_KEYSTORE_PASS" ] || PASS="--ks-pass env:ANDROID_KEYSTORE_PASS"
        "$BT/apksigner" sign --ks "$ANDROID_KEYSTORE" --ks-key-alias "${ANDROID_KEY_ALIAS:-release}" $PASS \
            --v1-signing-enabled false --v4-signing-enabled false $OUT/release.apk
        echo "packaged $OUT/release.apk"
    else
        echo "packaged $OUT/release.apk (unsigned: no ANDROID_KEYSTORE)"
    fi
    exit 0
fi

# ---- the games' data: Top Gear Rally's as a build for this machine converts it (the same in every
#      64-bit build of these sources), Boss Rally's disc less the installer and the video, its music
CONV=build/remastered/null-null
[ $BUILD = 0 ] && [ -f $CONV/tgrdata-jpn.bin ] || (unset CC; HOST=null RENDER=null GFLAG=-g0 ports/remastered/link.sh)
DISC=reference/brally/data/disc
[ -f $DISC/BRGlide.dll ] || fail "no Boss Rally disc at $DISC"
mkdir -p "$W/root/assets"
cp $CONV/tgrdata.bin $CONV/tgrdata-jpn.bin "$W/root/assets/"
rsync -aL --exclude 'brally.avi' --exclude '*.cab' --exclude '*.exe' --exclude '*.EXE' \
    --exclude '_INST32I.EX_' --exclude '_SETUP.DLL' --exclude 'dsetup*.dll' --exclude 'Msvcrt.dll' \
    --exclude 'BRD3D.dll' --exclude 'SETUP.INI' --exclude 'setup.*' --exclude 'Setup.BMP' \
    --exclude 'Autorun.inf' --exclude '*.url' --exclude 'layout.bin' \
    $DISC/ "$W/root/assets/disc/"
BIN=$BIN ports/remastered/music.sh "$W/root/assets/music/cd"
(cd "$W/root" && zip -q -X -r -0 ../base.apk assets)
"$BT/zipalign" -P 16 4 "$W/base.apk" "$W/aligned.apk"

KS=build/remastered/android-debug.keystore
KEYSTORE_PASS=toprally; export KEYSTORE_PASS      # (it guards nothing: the key is for this machine's builds)
[ -f $KS ] || keytool -genkeypair -keystore $KS -storetype PKCS12 -storepass $KEYSTORE_PASS \
    -alias game -keyalg RSA -keysize 2048 -validity 10950 -dname "CN=Top Gear Rally Remastered" 2>/dev/null
APK="$OUT/Top Gear Rally Remastered.apk"
"$BT/apksigner" sign --ks $KS --ks-key-alias game --ks-pass env:KEYSTORE_PASS \
    --v1-signing-enabled false --v4-signing-enabled false --out "$APK" "$W/aligned.apk"
rm -rf "$W"
echo "packaged $APK"
