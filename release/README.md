# Releases

What players download: Boss Rally (`ports/brally`), Top Gear Rally (`ports/tgrally`) and Top Gear
Rally Remastered (`ports/remastered`: Top Gear Rally's menus, with Boss Rally's engine running the
races), each a finished program for its system with none of the originals' data in it. The first
launch asks for the player's own copies and makes the data from them (`ports/setup`). Nothing here
builds, writes or changes a program on the player's machine.

| | macOS | Windows | Linux, x86-64 and ARM | Android, ARM and x86-64 | iPhone, iPad |
|---|---|---|---|---|---|
| Boss Rally, Top Gear Rally | `.zip` of the app | `.zip` of a folder | `.tar.gz` of a folder | | |
| Remastered | `.zip` of the app | `.zip` of a folder | `.tar.gz` of a folder | `.apk` | `.ipa` |

## The first launch

1. The dumps the game needs: the retail Boss Rally CD as BIN/CUE, a Top Gear Rally ROM (the USA's,
   Europe's or Japan's: the game is that cartridge's), or for Remastered the CD and the USA's and
   Japan's ROMs. It shows the MD5 it expects and each file's own. A file that does not match is used
   only after a warning the player accepts; on a phone the ROMs must match.
2. The data, made with progress shown. It is made in a folder beside its place and renamed when it is
   whole, so a setup that stops partway leaves nothing.
3. Ready: the dumps can be archived. Play.

| system | the data |
|---|---|
| macOS | `~/Library/Application Support/NAME/data` (in the app it would break its signature) |
| Windows | `data` beside the game; `%LOCALAPPDATA%\NAME\data` where that cannot be written |
| Linux | `data` beside the game; `~/.local/share/NAME/data` where that cannot be written |
| Android | the app's own files, `data`, left out of backups |
| iPhone, iPad | the app's Application Support, `data`, left out of backups |

The folder is described in `ports/setup/core/rb.h`. No program is written to it: of the disc's two
Windows libraries the game reads as data, only the sections it reads are kept (`disc.c`), since a
program that writes others is what virus scanners look for.

**Every later launch** finds the data and starts the game, with nothing asked. **After an update**
the cartridge's data is converted again from the raw copy in the folder, when another build of the
game converted it (`setup.txt` says which), again with nothing asked. The downloads have no `data` folder
in them, so unpacking one over an old version keeps it; one unpacked elsewhere copies the data of the
version last played, whose place is noted in the user's folder (`data.txt`).

Option (Mac) or Shift (Windows) held at launch, or `--setup`, asks for the dumps again: for another
Top Gear Rally cartridge, say.

On a computer the program the player starts is small (`ports/setup/mac`, `win`, `linux`): it checks the
data and starts the game beside it, `Contents/MacOS` on a Mac and `bin` elsewhere. That is how one Top
Gear Rally holds three cartridges' games, and one Linux folder the Vulkan and the OpenGL builds. On a
phone it is all one app.

Converting is the game's own work (`ports/tgrally/PORT.md`): on a computer the setup runs it with
`--convert`; a phone's app does it in itself, in one run, with a list of where the data's pointers are
(`sites.py`, made here from the same cartridges).

## Systems

Version 1.09. macOS 12 or later (Apple silicon and Intel); Windows 10 or later (64-bit, with Direct3D
12, or 11 on a PC without it); x86-64 Linux with glibc 2.31 or later (the Steam Runtime's: SteamOS 3,
Ubuntu 20.04, Debian 11, Fedora 32 or newer) and 64-bit ARM Linux with glibc 2.35 or later (Ubuntu
22.04, Debian 12), a Vulkan driver or OpenGL 3.3, and GTK 3 for the first launch; iOS 16 or later;
Android 8 or later with Vulkan.

## Signing

| what | with |
|---|---|
| Mac apps | Strut B, LLC's Developer ID, the hardened runtime, notarized and stapled |
| `.ipa` | nothing. An iPhone runs only an app signed for that iPhone, so the player signs it, with AltStore, Sideloadly or their own developer account. A signature of ours would be replaced, and a profile would show the team's name and its devices |
| `.apk` | one key of our own for every release (below). It is a file made on the Mac: no Google or Play Store account is involved. Android updates an app only with the key it had, so losing it means players must uninstall, and lose their data and saves |
| Windows | nothing yet |

Notarizing needs no password or key here: `build.sh` sends the apps through Xcode, with the account it is
signed in to (Settings, Accounts). The Android key is the one Strut B's games share:
`~/dkr-android.keystore`, made by the Diddy Kong Racing repository's `release/android_key.sh`, its password in this
Mac's keychain (`dkr-android-key`), where `build.sh` reads it. Neither belongs in the repository; keep a copy of
both somewhere else.

## The games

Each is a native port of a decompilation (`ports/README.md`): the game's own
code compiled for the machine, with a platform layer under it. Saves and
settings stay with the game: `saves` in its folder on Windows and Linux,
`NAME Saves` beside the app on a Mac (inside it they would break its signature,
and go with it in an update), the app's own storage on a phone. An update never
touches them. A copy with none yet takes the ones played last, or the ones
versions up to 1.08 kept in the user's application data, and leaves those as
they were; where its folder cannot be written its saves are in
that user folder, as they were: Application Support, `%APPDATA%` or `~/.local/share`
(`rb_game_saves`). Full screen: View > Enter Full Screen (Control-Command-F) on a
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
| `build.sh` | builds everything into `build/release/dist/VERSION/`; names the systems it should build when not all |
| `publish.sh` | builds and publishes them as a GitHub release, the Mac apps notarized and the `.apk`s signed |
| `version.py` | the release version: the average M2 progress over Top Gear Rally's three cartridges and Boss Rally, two decimals, rounded down, or its `RELEASE` while that is ahead |
| `sites.py` | where the pointers are in the cartridges' converted data, for the phones |
| `check_payload.py` | proves the shipped programs carry none of the games' data |
| `check_alignment.py` | proves the x86-64 game code never assumes 16-byte alignment of the original's data |
| `../ports/setup/core/` | the first launch's work, portable C: MD5, the cue sheet and ISO 9660 (Joliet) reader, the FLAC encoder, the disc icon's conversion, the data folder (`setup.c`) |
| `../ports/setup/mac/`, `win/`, `linux/` | its windows: AppKit, Win32, GTK 3 |
| `../ports/remastered/ios/Sources/Setup.swift`, `../ports/remastered/android/` (`SetupActivity.java`) | its screens on the phones |
| `../ports/setup/cli/` | the same without a window, for the release build and development; in no download |

## Building

```sh
release/build.sh                 # everything
release/build.sh windows         # some of it: macos, windows, linux, ios, android
release/publish.sh --dry-run    # the notes and files, nothing published
release/publish.sh              # tag vVERSION at HEAD (already pushed) and publish
```

Building needs Xcode's clang, the iOS SDK and xcodegen; mingw-w64 and
`tools/toolchains/windows/setup.sh` (SDL 3 for the controllers) for Windows;
for Linux `tools/toolchains/linux/setup.sh` (the Steam Runtime 3 SDK as the
sysroot, Ubuntu 22.04's for ARM, SDL 3) with Homebrew's lld and llvm; for Android the SDK, its NDK and
`tools/toolchains/android/setup.sh`; all cross-built from the Mac; and the dumps under
`reference/` that the ports already build from.

For checks, the setup windows take `--bin FILE --cue FILE --rom FILE --rom-jpn FILE`, and `--go` starts;
on a Mac `RB_SNAPSHOT=DIR` writes each page to DIR as a PNG and `RB_DATADIR` names another data folder.
