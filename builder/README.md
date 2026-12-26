# Rally Builder

A native app for macOS, Windows and Linux that builds a game from the player's own
copy of it: Boss Rally (`ports/brally`), Top Gear Rally (`ports/tgrally`), or
Top Gear Rally Remastered (`ports/remastered`: Top Gear Rally's menus, with Boss
Rally's engine running the races). Players download it from the repository's
Releases page; nothing here ships game data.

1. Which game.
2. What to build for (Remastered): the system the builder runs on, or Android,
   on ARM (nearly every phone and tablet) or x86-64: a signed .apk, from any of
   the builders whatever processor they run on themselves. On macOS also the iPhone (an .ipa,
   signed with the player's own Xcode signing when the Mac has a code-signing
   certificate with a provisioning profile for it, else unsigned, with a
   warning in red; it runs on the iPad too). Boss Rally and Top Gear Rally build
   for the builder's own system, and this page is skipped. The Linux builder for ARM
   builds the games for ARM Linux, the one for x86-64 for x86-64.
3. The dumps the game needs and the folder to build into: a Top Gear Rally
   ROM (the USA's, Europe's or Japan's cartridge: the build is that cartridge's
   game), the retail Boss Rally CD as BIN/CUE, or for Remastered the USA's and
   Japan's ROMs and the CD. The builder shows the MD5 it expects and each
   file's own. A file that does not match builds only after a warning the
   player accepts (Build Anyway): the build then skips the MD5 checks but
   still needs the dump's size and layout (an 8 MB ROM; a cue sheet and a
   MODE1/2352 BIN with the game's files), and a ROM is read as the cartridge
   its header's country code names.
4. The build: the code ships inside the builder; the data comes from the dumps.
5. The result: the app, the .ipa, the .apk or the folder, or an error screen with the
   reason the build stopped (and, after Build Anyway, which files did not
   match). A failed build leaves nothing in the folder. On Linux the folder
   holds a launcher (`Boss Rally.desktop`), and Add to Applications copies it
   to `~/.local/share/applications`, where the desktop's menu and Steam's Add a
   Non-Steam Game find it.

The result needs no dump nor this tree: it carries the cartridge's data (from
the end of its code on) converted for the game as `tgrdata.bin`, the CD's data track as `disc`
(BRGlide.dll's initialised data is read from there at start-up) and its audio
tracks as FLAC in `music/cd` (Boss Rally's soundtrack, and Remastered's PC
music). Remastered carries two cartridges' data, `tgrdata.bin` (the USA's) and
`tgrdata-jpn.bin` (Japan's), each made from its cartridge's data with the other's
front-end tune and three cars after it, made by the builder from the two ROMs as
`ports/remastered/tools/regionextras.py` makes them.

The games convert nothing when they run. The builder converts the cartridge's data once,
as it builds: it writes the data to a temporary file (`romdata.tmp`, `romdata-jpn.tmp`) in
a work folder of the build, runs the game it just staged with `--convert .` there (for an
iPhone build, the Mac Remastered from the payload, which lays its data out as the phone's
does) with the temporary files named in `TGR_ROMDATA` and `TGRP_ROMDATA`, moves the
`tgrdata.bin` (and `tgrdata-jpn.bin`) it makes into the build and deletes the work
folder. If the game fails to convert, the build fails with what it printed
(`ports/tgrally/PORT.md`, The memory model).

Version 1.07. The builder and every game it builds run on macOS 12 or later
(Apple silicon and Intel), Windows 10 or later (64-bit, with Direct3D 12,
or 11 on a PC without it) and x86-64 Linux with glibc 2.31 or later (the Steam
Runtime's: SteamOS 3, Ubuntu 20.04, Debian 11, Fedora 32 or newer; the builder
needs GTK 3, the games a Vulkan driver or OpenGL 3.3); Remastered's iPhone and
iPad app on iOS 16 or later, and its Android app on Android 8 or later with Vulkan.
On 64-bit ARM Linux the builder and the games need glibc 2.35 or later (Ubuntu 22.04,
Debian 12).

## Android: signing

Android installs only what is signed, and a newer build over an older one only when both have
the same key. So the first Android build makes a key of the player's own, and every later one uses it:

| system | the key |
|---|---|
| macOS | `~/Library/Application Support/Rally Builder/android-signing-key.pem` |
| Windows | `%APPDATA%\Rally Builder\android-signing-key.pem` |
| Linux | `~/.local/share/rally-builder/android-signing-key.pem` |

To build on another computer, copy the file there; without it the game has to be removed from the
device first, and its saves go with it. A key that cannot be read is an error, never replaced.
`RB_ANDROID_KEY=FILE` names another place for it.

No Android tools are needed. The builder ships the game's package without data or signature
(`android-arm64.apk`, `android-x86_64.apk`), adds the data and signs it itself (`src/core/apk.c`: APK
Signature Scheme v2, ECDSA over P-256, `sign.c`). The data is converted by the game the builder runs on,
which lays it out as the device's does.

## The games it builds

Each is a native port of a decompilation (`ports/README.md`): the game's own
code compiled for the machine, with a platform layer under it. Saves and
settings live in the player's user folder (Application Support on macOS and
iOS, `%APPDATA%` on Windows, `~/.local/share` on Linux), so a rebuild never
touches them. Full screen: View > Enter Full Screen (Control-Command-F) on a
Mac, Alt+Enter on Windows and Linux. A game controller is
picked up as it is plugged in everywhere: the GameController framework on the
Mac, SDL 3's gamepads on Windows and Linux (Xbox, PlayStation, Switch, plain
USB pads, the Steam Deck's own controls).

| game | source | what it is |
|---|---|---|
| Boss Rally | `ports/brally`, from `src/brally` (every function certified to behave as the retail game's, 78.6% of its bytes byte-exact) | the PC game as it shipped: its menus, keys, CD soundtrack and Quit Game; drawn with Metal on a Mac, Direct3D 12 or 11 on Windows, Vulkan or OpenGL 3.3 on Linux |
| Top Gear Rally | `ports/tgrally`, from `src/tgrally` (byte-exact, every function, all three cartridges) | the cartridge the ROM is from: the USA's, Europe's (at its own 25 frames a second, PAL 50 Hz) or Japan's (its own title, text and real liveries), drawn as the N64's RDP drew it; saves on a Controller Pak kept as a file, and Europe's and Japan's settings on the cartridge's EEPROM. Beyond the cartridge: Options > Keys and Pad (the keys and gamepad buttons for each of the N64 pad's), Exit Game on the pause menu and Escape on the main menu (`ports/tgrally/PORT.md`) |
| Top Gear Rally Remastered | `ports/remastered`, both ports in one app | Top Gear Rally's menus and seasons with every race run by Boss Rally's engine, races at 60 ticks a second; the USA cartridge's menus, titled Rally Remastered, with a pause screen over the blurred game (controls, full screen, FPS, music and sound volume, soundtrack, units, Quit Race, Quit Game) and ten saved games on a carousel; the window's own size and shape, view distance unlimited; all six cars Japan and the USA differ by; Europe's and Japan's cheats; two players split screen; one set of controls for the menus and the races, every on-screen prompt naming your own; controller rumble (the Rumble Pak's, in every race); the paint shop by mouse and touch; no loading screens; touch on the iPhone and iPad (`ports/remastered/README.md`) |

## Layout

| path | what |
|---|---|
| `src/core/` | portable C: MD5, the cue sheet and ISO 9660 (Joliet) reader, the FLAC encoder (`flac.c`), the disc icon's conversion (`icon.c`), the Android package and its signature (`apk.c`, `sign.c`), the build itself (`build.c`) |
| `src/mac/` | the AppKit front end, the app's Info.plist, and `ios_sign.sh` (finds the player's Xcode signing and signs the iPhone build with it) |
| `src/win/` | the Win32 front end, its manifest and version resources |
| `src/linux/` | the GTK 3 front end (and `--cli`, the same build without a window) |
| `build.sh` | builds the three builders into `build/builder/dist/`: the macOS app, a Windows zip of the exe with the three games' executables and icon beside it in `games\`, and the Linux AppImages (x86-64, ARM) with them in `usr/share/rally-builder/games`; Remastered's two Android packages in every one |
| `release.sh` | builds and publishes them as a GitHub release |
| `version.py` | the release version: the average M2 progress over Top Gear Rally's three cartridges and Boss Rally, two decimals, rounded down, or its `RELEASE` while that is ahead |
| `check_payload.py` | proves the shipped game executables carry none of the games' data |
| `check_alignment.py` | proves the x86-64 game code never assumes 16-byte alignment of the original's data |

## Building

```sh
builder/build.sh                 # build/builder/dist/RallyBuilder-VERSION-{macOS,Windows}.zip, -Linux-{x86_64,arm64}.AppImage
builder/build.sh linux           # one of them (macos, windows, linux; any of the three)
builder/release.sh --dry-run     # the release notes and files, nothing published
builder/release.sh               # tag vVERSION at HEAD (already pushed) and publish
```

The payload is the games built without their data (`ports/brally` with
`IMAGE=runtime`, `ports/tgrally` with `ROMDATA=file` once for each cartridge,
`tgrally`, `tgrally-eur` and `tgrally-jpn`, and `ports/remastered` built from
them): on macOS drawn with Metal, universal, with Remastered's iPhone
app beside them (unsigned, `ios/build.sh
--payload`); on Windows drawn with Direct3D 12, or 11 where the PC has no
12 (each game picks when it starts); on Linux, for each processor, with Vulkan, with an OpenGL 3.3
build of each beside it for a machine without a Vulkan driver (the builder
picks).
Building needs Xcode's clang, the iOS SDK and xcodegen; mingw-w64 and
`tools/toolchains/windows/setup.sh` (SDL 3 for the controllers) for Windows;
for Linux `tools/toolchains/linux/setup.sh` (the Steam Runtime 3 SDK as the
sysroot, Ubuntu 22.04's for ARM, SDL 3, the AppImage runtimes) with Homebrew's lld, llvm and squashfs; for Android the SDK, its NDK and `tools/toolchains/android/setup.sh`; all
cross-built from the Mac (`ports/brally/tools/linuxcc.sh`); and the dumps under
`reference/` that the ports already build from (`check_payload.py` reads them
to prove their absence).

The front ends take arguments for a scripted run:
`--game br|tgr|remastered --dest DIR --bin FILE --cue FILE --rom FILE --rom-jpn FILE`, and `--target` with `android` (ARM), `android-x86_64` or the builder's own system (`mac`, `ios`, `windows`, `linux`);
on Windows and Linux `--build` starts the build at once, and on Linux `--cli`
builds without a window, its progress on the terminal (`RB_BUILD_ANYWAY=1`
builds from dumps that do not match). `RB_SNAPSHOT=DIR` makes the macOS app write
each page it shows to DIR as a PNG.
