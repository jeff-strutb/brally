#!/bin/sh
# release/publish.sh: build the games for every system (release/build.sh) and
# publish them on the repository's GitHub Releases page as vVERSION.
#
# VERSION is version.py's: the average of the decompilations' M2 progress, or
# its RELEASE while that is ahead of M2.
# The release is tagged at HEAD as it is when this starts, which must
# already be on GitHub. Running it
# again at the same version replaces the files of that release.
#
# The Mac apps go out notarized, through the account Xcode is signed in to, and
# the .apks signed with ~/dkr-android.keystore, whose password is in the keychain.
# The .ipa goes out unsigned.
#
# Usage: release/publish.sh [--dry-run]
set -e
cd "$(dirname "$0")/.."
PY=.venv/bin/python
[ -x $PY ] || PY=python3
DRY=0
[ "$1" = --dry-run ] && DRY=1

VERSION=$($PY release/version.py)
TAG=v$VERSION
DIST=build/release/dist/$VERSION
FILES=
for N in Boss-Rally Top-Gear-Rally Top-Gear-Rally-Remastered; do
    FILES="$FILES $DIST/$N-$VERSION-macOS.zip $DIST/$N-$VERSION-Windows.zip"
    FILES="$FILES $DIST/$N-$VERSION-Linux-x86_64.tar.gz $DIST/$N-$VERSION-Linux-arm64.tar.gz"
done
R=$DIST/Top-Gear-Rally-Remastered-$VERSION
FILES="$FILES $R-iOS.ipa $R-Android-arm64.apk $R-Android-x86_64.apk"

if [ -n "$(git status --porcelain -- release ports)" ]; then
    echo "publish: release/ or ports/ has uncommitted changes; commit them first" >&2
    exit 1
fi
if [ $DRY = 0 ] && [ ! -f "${ANDROID_KEYSTORE:-$HOME/dkr-android.keystore}" ]; then
    echo "publish: no Android key (release/README.md, Signing): Android installs only signed apps" >&2
    exit 1
fi
git fetch -q origin
REV=$(git rev-parse HEAD)          # the commit checked here is the one tagged, whatever lands meanwhile
if [ $DRY = 0 ] && ! git merge-base --is-ancestor $REV origin/main; then
    echo "publish: HEAD is not on origin/main; push it first" >&2
    exit 1
fi

[ $DRY = 1 ] || export NOTARIZE=1
VERSION=$VERSION release/build.sh
for f in $FILES; do
    [ -s $f ] || { echo "publish: no $f" >&2; exit 1; }
done

NOTES=$(mktemp)
$PY release/version.py --detail | sed '$d' > $NOTES.m2
cat > $NOTES <<EOF
Three games, each a finished native program for your system:
- **Boss Rally** (PC, 1999), from your retail CD, with its CD soundtrack.
- **Top Gear Rally** (Nintendo 64, 1997), from your cartridge ROM: the USA's, Europe's or Japan's. You play that cartridge's game.
- **Top Gear Rally Remastered**, from the USA and Japan ROMs and the CD: Top Gear Rally's menus, seasons and soundtrack, with every race run by Boss Rally's engine on the same tracks.

The games' data is copyrighted, so it is not included. The first time you start a game it asks for your own copies, checks them by MD5 and makes its data from them. That happens once: from then on the game starts straight away, updates keep the data, and your files are no longer needed to play.

The games are the decompilations' own code, compiled natively: Top Gear Rally's is byte-exact to each of its three cartridges, every function, and Boss Rally's behaves exactly as the retail game does, every function, most of them byte-exact too. Their byte-exact (M2) progress, and the average over the three cartridges and Boss Rally:
\`\`\`
$(cat $NOTES.m2)
\`\`\`

### In this release
- **Saves stay with the game**: saves and settings are now kept in the \`saves\` folder inside the game's own folder on Windows and Linux, and in the *game* Saves folder beside the app on macOS, no longer in AppData, ~/.local/share or Application Support. The first start copies the saves you have there and leaves the old ones as they were. If the game cannot write to its own folder, it saves in those system folders as before. On phones they are inside the app, as before.
- Network play works with 1.06, 1.07 and 1.08.
- The new save folders have been checked on Windows and macOS; the Linux builds have not been run yet.

### Earlier, in 1.08
- **No more Rally Builder**: the games are now downloads of their own, already built. The first launch asks for your BIN/CUE or ROMs, as Rally Builder did, and makes the game's data. It builds no program. Your saves from games Rally Builder built carry over on macOS, Windows and Linux.
- **macOS**: the games are signed and notarized by Apple.
- **Remastered on Android**: a ready-made .apk, set up on the device itself.
- **Remastered on the iPhone and iPad**: a ready-made .ipa, set up on the device itself; no Mac needed.
- **Windows**: nothing in the games opens or uses a console or the command shell.
- The first launch has been run on Windows and macOS, and on an emulated ARM Android phone and a simulated iPhone, not yet on real phones; the Linux and x86-64 Android builds have not been run at all. Please report what you find.

### Earlier, in 1.07
- **Remastered on Android**: every Rally Builder, on macOS, Windows and Linux, also builds Remastered for Android phones and tablets, on ARM (nearly all of them) or x86-64: choose it on the page after the game's. You get a signed .apk to copy to the device and open there. It needs Android 8 or later and Vulkan, and is played by touch as on the iPhone, or with a controller.
- **Linux on ARM**: Rally Builder came for 64-bit ARM Linux too, and builds all three games for it.
- **Remastered on the iPhone and iPad, touch**: tapping Select and Go Back in the menus works again, and so does the pause button. It now shows in the menus as well as in races and opens the pause screen, where everything can be tapped: the Graphics and Controls pages, the volumes, Restart and Quit Race. An arrow at the top left goes back a page. A tap leaves a demo again.
- **Remastered, demos**: Escape pressed in a demo no longer opens the pause screen later, back in the menus.
- **Remastered, Graphics page**: HUD Size no longer shows dots where the lettering has no such character.
- Network play works with 1.06.

### Earlier, in 1.06
- **Remastered, analog gas and brake**: a controller's triggers are pedals: the right one accelerates and the left one brakes by how far you press them. The buttons work as before, and a trigger you gave to something else on the Controls page does only that (issue #7). On the iPhone and iPad the touch controls stay on or off.
- **Remastered, Graphics page**: a new page on the pause screen. Full Screen and Show FPS moved there, and three settings are new:
  - **FPS Cap**: off, or 30 to 240 frames a second, in the menus and in races; the game's own speed does not change (issue #19).
  - **HUD Size**: 80% to 150%, for a race's HUD and mirror (issue #13). It does not apply to a split screen with one view above the other.
  - **Anti-Aliasing**: smoother edges in races. It draws four times the pixels, so it needs a graphics card with room to spare; it is off to start with.
- **Remastered, network play**: 1.06 does not play with 1.05.

### Earlier, in 1.05
- **Remastered, network play**: up to four players race each other, each on their own machine, from the main menu's new Network Play. Choose Host Game or Find Game, then meet in a lobby: each player picks a car and says when they are ready, and the host picks the track, the laps and the weather and starts the race. The results follow, then the lobby again. It works between machines on one network, any system with any other, and from iPhone to iPhone without a network, over Bluetooth or the phones' own Wi-Fi. Everybody needs this same version. A car's colour is seen by all; its livery and loaded decals only by its own player. This is new, so please report what you find.
- **Remastered, dark lines on the road**: the thin dark lines across the track at high resolutions should be gone. The original game rounds each corner it draws to a quarter of a pixel, which opened gaps between the track's pieces; Remastered now rounds to 1/256 (issue #18).
- **Remastered, celebration**: the end-of-season celebration shows your own car, in its colour and livery, not Boss Rally's stock one (issue #17).
- **Remastered on the Mac**: the game keeps its pace while another window covers it; it had all but stopped.
- **Top Gear Rally and Remastered, Direct3D 12 on Windows**: fixed a list of free textures that could be written past its end.

### Earlier, in 1.04
- **Remastered, car colour and skin**: the car you set up is the car you race. The colour chosen on the car select, Japan's livery and decals loaded there now go with the car into the race; every race had used Boss Rally's own livery in its stock colour (issue #16). On a controller, hold the right stick left, up or right for red, green or blue and press up or down to change it.
- **Remastered, pause screen**: a direction held in the menu repeats at the same speed at any frame rate. At several hundred frames a second the selection had run away (issue #13).

### Earlier, in 1.03
- **Fully native**: both games now run as their own code compiled for your machine, with nothing emulated. Top Gear Rally no longer goes through a model of the N64's graphics chip, operating system or memory, and Boss Rally no longer goes through Glide, DirectX or Windows messages: each draws with the system's own graphics (Metal, Direct3D, Vulkan or OpenGL) and reads its data as native objects.
- **Windows, Direct3D**: on Windows the games now draw with Direct3D 12, or Direct3D 11 where 12 is not available, in place of Vulkan and OpenGL.
- **All three games, faster**: the renderers gather each frame's drawing into far fewer draws and keep several frames in flight, and Top Gear Rally runs natively rather than through a model of the N64's graphics chip, operating system and memory.
- **Top Gear Rally, converted once**: the cartridge's tracks, cars, models, textures, sounds and music are converted when the game is built, not each time the game loads them.
- **Boss Rally, force feedback**: a controller with a motor rumbles where the game used a force-feedback wheel.
- **Remastered, sound**: the game's sound goes out at 44.1 kHz, Boss Rally's own rate, unconverted. A sound restarted in a race no longer starts loud and cuts off.
- **Remastered, race loading**: the black before a race fills the whole window from its first frame, not the 4:3 middle first.
- **Remastered, start-up**: no Controller Pak warning screen; saves are the game's own.

### Earlier, in 1.02
- **Remastered, championship opponents**: the other cars in a championship race, and their pace, now follow your season and race, as Top Gear Rally's do. Every race had used the first season's field.
- **Rally Builder, file checks**: each file is checked once, on its own, when you choose it, and its result stays. Choosing the build folder, moving between pages or choosing the other disc file no longer checks it again, so a good BIN no longer turns red; choose the .bin and the .cue each (issue #2).

### Earlier, in 1.01
- **Remastered, chase camera**: the camera behind the car follows it smoothly again, swinging out and catching up as the original game's does. Since the races moved to 60 ticks a second it had followed the car almost rigidly (issue #9).
- **Rally Builder, disc check**: choosing the BIN before the CUE could make the builder report a good disc image as not matching. Each file's check now has its own buffer (issue #2).

### Earlier, in 1.0
- **Remastered, pause screen**: Escape, or Start (Menu) on a controller, now opens a pause screen over the game, blurred behind it, in the menus and in races; press it again to carry on. It holds Controls (each player's keys and buttons, listed by what they do), Full Screen, Show FPS, Music and Sound volume, Soundtrack (Top Gear Rally USA's, Japan's or Boss Rally's CD), Units, Quit Race in a race, and Quit Game. It replaces the options screens and the race's own pause, and a race left in the background (the window losing focus) waits on it too. The game now starts full screen with the FPS counter off and always fills the window at its own shape: Widescreen and View Distance are no longer options.
- **Remastered, View Distance**: every view, split screens and the mirror included, now sees to the original game's distance (400) on every track, so far track pieces no longer pop in over the sky. The game's texture memory is no longer limited to the original card's 4 MB.
- **Remastered, logo signs**: the Boss Rally logo signs around the tracks show Boss Rally's logo, Top Gear Rally's USA logo or its Japanese one, each only where its shape fits the sign; a sign no logo fits keeps its own.
- **Remastered, liveries and horn**: on the car select, a car Japan's cartridge only repainted is one car: up and down change its livery where it stands, its name saying which (TYPE-CE: JAPAN). Horn is a new control for each player (Left Shift, G, or pressing the left stick).
- **Remastered, menus and demos**: the Soundtrack's Japan choice switches the menus' tune at once; the controller banner shows only when a controller comes or goes; an attract demo shows no frame rate and any key or button leaves it.
- **Remastered, saved games**: a new Saves row on the main menu shows ten slots on a turning carousel, as the old options screen turned. Each shows the course its championship is on, its slot number, and its season, round and when it was saved. Save into an empty slot; choose a used one to load, overwrite or delete it, each asked once more. Progress is still kept as you play; the Controller Pak and Game Pak loads and the save prompts are gone. What you have opened and your championship carry over from earlier versions; the slots start empty.
- **Remastered, one set of menus**: Top Gear Rally (USA)'s menus, titled Rally Remastered, are the game's menus now. Japan's menus, Boss Rally's menus, Credits and Quit are gone (Quit Game is on the pause screen). The car select lists every car of both cartridges.
- **Remastered, controls**: new defaults: on the keyboard Z accelerates, X brakes, Enter selects and Backspace goes back; on a controller the bottom face button (Cross, A) accelerates and selects and the right one (Circle, B) brakes and goes back. Controls saved by an earlier version are set to these once.
- **Remastered, start screen**: Top Gear Rally's Japanese logo, its USA logo and Boss Rally's side by side.
- **Remastered, fixes**: the sky no longer shows lines where its panels meet: each track's sky is joined into one seamless picture from the game's own sky art. Far scenery now fades into the distance instead of showing track pieces the game never meant to be seen. The pause screen's lettering is shaded as the cartridge shades it. Every car that Japan's cartridge paints differently now wears Japan's livery, not only some of them.
- The pause screen's blur has been checked with Metal on a Mac and with Vulkan and OpenGL on Windows; this release has not yet been run on Linux or on the iPhone and iPad.

### Earlier, in 0.991, 0.99, 0.98, 0.97, 0.96, 0.95 and 0.94
- **Remastered, one save**: Boss Rally's menus, Top Gear Rally (USA)'s and Top Gear Rally (PAL/Japan)'s now share one save. Every car, course and weather you open is open in all three at once, and saved as it happens, with no Load needed. The championship is one championship too: the two games' seasons turn out to be the same rounds, races and points, so you can finish a race in one set of menus and carry on in another. In Boss Rally's menus continue it from AutoSave. The first time you run this version your existing saves join in: everything they opened, and the season furthest on as the championship. Starting a new championship in Boss Rally's menus, or loading an older save, replaces the one championship once you race; what you have opened is never lost. Erasing Japan's Game Pak season now starts all three afresh, and the unlock cheat now stays. This is new: real championship runs across the menus have not been played through yet, so please report what you find.
- **Remastered, one car, in Boss Rally's menus too**: either version of a pair now opens both, and Type-MN follows the Helmet.
- **Linux**: Rally Builder now runs on Linux, as an AppImage, and builds all three games for it, drawn with Vulkan or OpenGL 3.3. Controllers are picked up as they are plugged in, and the Steam Deck's own controls are meant to work the same way. The result page's Add to Applications puts the game in your desktop's menu, where Steam's Add a Non-Steam Game finds it, for Game Mode on a Steam Deck. This is the first Linux release: it was built and checked on a Mac and has not yet been run on a Linux machine or a Steam Deck, so expect rough edges and please report what you find. It runs under X11 or Xwayland; there is no native Wayland yet.
- **Windows, controllers**: PlayStation, Switch Pro, 8BitDo and plain USB pads are now picked up as they are plugged in, not only Xbox ones, and Remastered's rumble works on any of them with a motor.
- **Remastered, players' controllers on screen**: at start-up, and for three seconds whenever a controller is plugged in or out, the top left of the screen shows PLAYER 1 and PLAYER 2 with each one's controller by name, in the lettering of whichever screen is up. Without a controller player 1 shows KEYBOARD (TOUCH on the iPhone and iPad); the PLAYER 2 line appears with a second controller, which is player 2's at once.
- **Remastered, player order on the Mac**: fixed: with two controllers on a Mac, a press on player 2's swapped the players. Controllers now belong to the players in the order they were connected, on every system.
- **Remastered, one car, two versions**: Japan's cartridge replaced three cars with its own (Type-RS with Type-PJ, Type-M3 with Type-TR, the Helmet with Type-MN). Each pair is now one car on the car select: left and right step through the cars, and up and down switch the car between the USA's version and Japan's, whichever menus you are in. A line under the car's name says what up or down brings and names your own keys (on the iPhone, swipe up or down); in two-player each player switches their own. The version you last chose stays for the next pair. Boss Rally's own menus do the same on Car Setup: a new Version row under Car says USA or Japan and switches it, and Car steps each pair as one car.
- **Remastered, the games' boxes**: the Music and Menus choices show the box of the game they pick instead of a monitor or a console: Top Gear Rally's USA box, its Japanese box for PAL/Japan, or Boss Rally's. On Top Gear Rally's options screen each is a 3D box in its art's own proportions, turning on the ring as the other icons do, and when you change the choice it spins round to the next box. Boss Rally's Remaster Options page shows a picture of the same box.
- **Remastered, Menus waits for you**: choosing other menus on the options screen no longer switches the moment you press. The Menus row shows your choice and the other menus take over when you leave the options screen, on their main menu. Boss Rally's Remaster Options page works the same way: Menus there says which menus you have chosen, and Back takes you to them.
- **Remastered, button prompts in the cartridge's style**: the A and B prompts at the foot of the menus and on the popups are drawn as Top Gear Rally's own round N64 buttons, A blue and B green and lit from the upper left as the cartridge's pictures are, instead of square key caps. Each still names your own key or pad button; a longer name (ENTER, ESC) gets a longer button with round ends.
- **Remastered, Reset Car**: a new control puts your car back on the road, as the game already does by itself for a car stuck on its roof, without waiting for that to happen. Each player resets their own car: Backspace for player 1 and Y for player 2 on the keyboard, the View button on a pad; change them on the controller screen. Your existing controls are kept: where you had already given one of those keys or buttons to something else, Reset Car starts unset.
- **Build Anyway**: a dump whose MD5 does not match (another release of the game, a modified copy, a different rip) no longer stops you. Choose it and press Build: the builder lists the files that do not match and warns that the build may fail or the game may not work properly, then builds if you choose Build Anyway. A ROM is read as the cartridge its header names. If the build fails, an error screen says why, names the files that did not match, and nothing is left behind in the folder.
- **Top Gear Rally**: all three cartridges. The USA's, Europe's (at its own 25 frames a second, PAL 50 Hz, with its Game Pak saves) and Japan's (its own title, Japanese text and real liveries, its three cars): give the builder any of the three ROMs.
- **Remastered, menus**: Menus chooses Top Gear Rally (USA), Top Gear Rally (PAL/Japan) (Japan's own menus, title and liveries, in English, with the cartridge's Game Pak saves) or Boss Rally's own. Music chooses Boss Rally's CD, Top Gear Rally (USA) or Top Gear Rally (PAL/Japan) (the two cartridges' front-end tunes).
- **Remastered, cars and cheats**: Japan's Type-PJ, Type-TR and Type-MN as versions of the Type-RS, Type-M3 and Helmet they replaced, each unlocked with its twin. Europe's and Japan's cheats, on your own controls: on the main menu hold Gear Up and Gear Down and press Change View three times for every car, course and weather; in a race, Gear Up, Gear Up, Steer Right, Accelerate, Change View, Steer Right finishes it in first place.
- **Remastered, controls**: one set of controls for the menus and the races, every action one N64 button, with keyboard defaults where no key does two things (X select and accelerate, Z back and brake, the arrows steer and move, W and Q change gear, Escape pauses); rebind anything on the controller screen. Every prompt on screen names your own key or pad button; on the iPhone and iPad they say tap and swipe.
- **Remastered, rumble**: a game controller shakes as Top Gear Rally's Rumble Pak did, in every race (on Windows and Linux any pad with a motor, Core Haptics on the Mac, the iPhone and the iPad).
- **Remastered, paint shop**: works by mouse and by touch: the cursor follows the pointer, a click or a finger paints, drags out lines and shapes, picks tools and colours and presses a popup's buttons; the right button (a two-finger tap) is B.
- **Remastered, everything else**: no loading screen before a race (they load in under a tenth of a second); widescreen menus that slide and wipe to the window's edges; on the iPhone and iPad no Quit, no two-player screen and no network play. Fixed: a championship round's end no longer crashes, and coming back to Top Gear Rally's menus from the other menus no longer drops into the attract demo.

### Download
Each file is named for its game, then its system.
- **macOS** (12 or later, Apple silicon and Intel): \`-macOS.zip\`. Unzip it, move the app to Applications and open it.
- **Windows** (10 or later, 64-bit, Direct3D 12 or 11): \`-Windows.zip\`. Unzip the whole folder and start the .exe named for the game; keep the \`bin\` folder beside it. It is not signed: if SmartScreen stops it, choose More info, then Run anyway.
- **Linux** (x86-64, glibc 2.31 or later: Ubuntu 20.04, Debian 11, Fedora 32, SteamOS 3 or newer; a Vulkan driver or OpenGL 3.3; GTK 3 for the first launch): \`-Linux-x86_64.tar.gz\`. Unpack it and start the program named for the game. On a Steam Deck, set it up in Desktop Mode; Add to Applications then puts it where Steam's Add a Non-Steam Game finds it.
- **Linux on 64-bit ARM** (glibc 2.35 or later: Ubuntu 22.04, Debian 12 or newer): \`-Linux-arm64.tar.gz\`.
- **Android** (8 or later with Vulkan, Remastered): \`-Android-arm64.apk\`, or \`-Android-x86_64.apk\` for the few devices that need it. Open it on the device; Android asks once whether to allow apps from there. It installs beside a copy Rally Builder made, whose saves stay with that copy.
- **iPhone and iPad** (iOS 16 or later, Remastered): \`-iOS.ipa\`. It is not signed: install it with the tool you prefer, such as AltStore or Sideloadly, or your own developer account, which signs it for your device. With a free Apple ID it has to be signed again every 7 days. To update, install the new one over the old with the same Apple ID and tool: your data and saves stay. Deleting the app erases both.

To update on Windows or Linux, unpack the new version over the old one, or anywhere else: it finds the data you already made. On the others, install over the old one.

### What it needs
| Game | Your dump | MD5 |
|---|---|---|
| Top Gear Rally (for Top Gear Rally: any one; for Remastered: the USA's and Japan's) | ROM of the cartridge | USA \`6f7030284b6bc84a49e07da864526b52\`, Europe \`1698508f521280d0a80e078ec981d4ac\`, Japan \`6e0af13dcefee6a11c4d7262206d6d2d\`, in .z64 byte order (.v64 and .n64 dumps are accepted) |
| Boss Rally (for Boss Rally and Remastered) | BIN/CUE image of the retail CD | BIN \`31c64f9b1e09788c2dfc384b44af8f6c\`, CUE \`a48a4a5860558177c3041afee57e03c9\` (another ripper's cue sheet with the same track layout is accepted) |

### Where the data goes
- Windows and Linux: the \`data\` folder beside the game, or your user folder if the game's own cannot be written.
- macOS: \`~/Library/Application Support/\`, in the folder named for the game.
- Android, iPhone and iPad: inside the app. Deleting the app deletes it, so keep your files archived.

### Playing
- Full screen: View, Enter Full Screen (Control-Command-F) on a Mac, Alt+Enter on Windows and Linux (in Steam's Game Mode it is full screen already).
- **Boss Rally** is the PC game as it shipped, its menus and its keys; its pause menu has Quit Game.
- **Top Gear Rally** is the cartridge your ROM is from: the USA's and Japan's at their own 30 frames a second, Europe's at its 25 (PAL). Saves are a Controller Pak kept with the game, and Europe's and Japan's Game Pak (EEPROM) beside it. A gamepad or the keyboard is the N64 pad (X or Return is A, Z is B, the arrows the stick, Escape START); Options, Keys and Pad changes that. Escape on the main menu, or the pause menu's Exit Game, quits.

### Top Gear Rally Remastered
The menus are Top Gear Rally's; each race is run by Boss Rally's engine at 60 ticks a second and its result goes back into Top Gear Rally's results, season and records. They are the USA cartridge's, titled Rally Remastered, with every car of both cartridges on the car select. Escape, or Start on a controller, opens the pause screen over the blurred game, in the menus and in races: **Controls** (each player's keys and gamepad buttons, by what they do), **Graphics** (full screen, show FPS, FPS cap, HUD size and anti-aliasing), **Music** and **Sound** volume, **Soundtrack** (Top Gear Rally USA's, Japan's or Boss Rally's CD), **Units**, **Quit Race** and **Quit Game** (not on the iPhone and iPad). The game fills the window at its own shape. **Saves** on the main menu keeps ten saved games on a carousel: save, load, overwrite and delete; your progress is also kept as you play. Two players race split screen on a desktop, side by side. Change View steps through the car's view, the chase view and the bonnet, Reset Car puts a stuck car back on the road, and Horn sounds your car's horn. A controller's triggers are the gas and the brake, by how far they are pressed. A game controller rumbles as the Rumble Pak did. The paint shop works by mouse and touch. On the iPhone and iPad, touch drives it: in a race a finger on the right steers and accelerates, one on the left brakes; in the menus, tap and swipe; the button with two bars, or two fingers, pauses, and the arrow at the top left goes back. Android is the same.

Saves live with the game: the \`saves\` folder inside its own folder on Windows and Linux, the *game* Saves folder beside the app on macOS, and inside the app on Android, the iPhone and the iPad. Updating never touches them, and saves from earlier versions are brought over the first time you play. Source: [release/](https://github.com/jeff-strutb/brally/tree/$(git rev-parse HEAD)/release), [ports/](https://github.com/jeff-strutb/brally/tree/$(git rev-parse HEAD)/ports).
EOF

if [ $DRY = 1 ]; then
    cat $NOTES
    ls -la $FILES
    exit 0
fi
if gh release view $TAG >/dev/null 2>&1; then
    # the same version again: its tag moves to the source these files are from
    git tag -f $TAG $REV >/dev/null
    git push -q -f origin refs/tags/$TAG
    gh release upload $TAG $FILES --clobber
    gh release edit $TAG --notes-file $NOTES
else
    gh release create $TAG $FILES --target "$REV" --title "Boss Rally, Top Gear Rally and Remastered $VERSION" --notes-file $NOTES
fi
rm -f $NOTES $NOTES.m2
gh release view $TAG --json url -q .url
