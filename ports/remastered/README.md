# Top Gear Rally Remastered

Top Gear Rally's menus (or Boss Rally's, the player's choice) with Boss Rally's engine running the races, on macOS,
Windows, Linux, the iPhone and Android. Nothing here is byte-matched; both games are the
native ports (`ports/tgrally`, `ports/brally`) built as libraries, with what
Remastered adds laid over them (`tree.sh`).

## How it fits together

| piece | what |
|---|---|
| `tree.sh` | the two ports as Remastered builds them: each port, Remastered's own files over it (`brally/`, `tgrally/`, at the paths they take in the port), its changes to the port's files applied (`patch/brally`, `patch/tgrally`, one unified diff a file, no fuzz). `make ROOT` builds a tree, `save ROOT` turns an edited tree back into files and patches, `check ROOT` says whether it would. A patch that stops applying stops the build: the port moved under it |
| `brally/`, `patch/brally` | Boss Rally as Remastered has it: the race that fills any window, the races run for Top Gear Rally's menus (`race_handoff.c`, `host_race.h`), split screen and the players' controls (`race_pads.c`), Top Gear Rally's Rumble Pak (`rm_rumble.c`), the races with other machines (`race_net.c`), the pause menu's Remaster Options and frame rate (`pause_options.c`), its own menus as the app's (`race_handoff.c`, `br_menus_run`), their Remaster Options page (`src/core/menus/rm_menuopts.cpp`, `rm_menuicons.c`) and their 16:9 layout (`src/core/drawing/rm_menuwide.c`), the music hooks (`audio.c`) |
| `tgrally/`, `patch/tgrally` | Top Gear Rally as Remastered has it: the race that fills any window (`view.c`, `gfx/rcp.c`), the hand-over of the races and of the menus (`src/racing/handoff.c`), touch (`os/touch.c`), the frame rate (`drawing/frameloop.c`), the music's mute (`audio/mixer.c`) |
| `platform/options.c` | the settings the pause screen sets: kept in the save folder (`remaster.cfg`), applied to both games |
| `platform/pause.c`, `ui.c` | the pause screen, over either game, and its panel's drawing in Top Gear Rally's letters |
| `platform/overlay.c`, `ov_metal.m`, `ov_vulkan.c`, `ov_gl.c` | the pause screen over the held game's blurred picture, on the GPU, one module an API for both games' renderers |
| `platform/saves.c`, `progress.c` | the saved games' slots, and the one save they hold |
| `tools/menuicons.py` | Boss Rally's Remaster Options page's pictures of the three games' boxes (`boxicons.py`'s, still, seen from the left and above), into `brally/src/core/menus/rm_menuicons.c` |
| `platform/net/` | the network game: finding one, the lobby, the race's controls, the links between iPhones |
| `platform/controls.c` | the two players' controls: kept in the save folder (`controls.cfg`), read by both games |
| `platform/pace.c` | the FPS cap, for whichever game is in front |
| `tools/handicons.py` | the options screen's monitor and console icons and Network Play's three, built by hand in a few hundred triangles of flat colour as the game's own icons are, their sizes, heights and colours measured off renders of a monitor and a console model, into `tgrally/platform/os/rm_icons.c` |
| `tools/boxicons.py` | the games' boxes the options screen turns for Music and Menus: Top Gear Rally's USA and Japanese boxes and Boss Rally's, each of its front picture's proportions, its faces textured from `ports/common/assets/boxart` in tiles of TMEM's size (Boss Rally's back shows its front: there is no back picture), its edges the colour of the front's edge they meet, into `tgrally/platform/os/rm_boxes.c` |
| `ports/tgrally/link.sh`, `HOST=lib` | Top Gear Rally as `libtgrally.a`, its `main()` as `tgr_main` |
| `ports/brally/link64.sh`, `HOST=lib` | Boss Rally as `libbrally.a`, its `main()` as `br_main` |
| `platform/thunks.c` | each game's calls to the host for the window, input, sound and folders, sent on to `mux_tgr_*` or `mux_br_*` |
| `platform/mux.c` | the one real host (`host/macos`, `host/windows`, `host/null`, the iPhone's Swift) shared between the two |
| `platform/main.c` | the process: Top Gear Rally on the main thread (on the iPhone, `rm_main` on a thread of the app's), Boss Rally started on its own thread at the first race |
| `link.sh` | makes the tree (`OUT/tree`), builds both libraries in it, makes each one object (its thunks inside, only its entry points global: the two games share some hundred function names), links the executable |
| `package_app.sh` | `Top Gear Rally Remastered.app` (macOS) |
| `music.sh` | Boss Rally's CD audio as FLAC, the PC's music, into the app (`package_app.sh`, `ios/build.sh`) |
| `tools/` | `mixcheck.sh`, the music's routing in `mux.c` checked against computed values; `paintcheck.py`, the paint shop by pointer, headless (below) |
| `ios/` | the iPhone app: `build.sh`, the xcodegen project, and in `Sources` the Swift host under the multiplexer (the Metal layer, events, Core Audio, the save folder) and the touch controls |
| `icon.png` | the app's icon (the `.icns` on macOS, `icon.ico` beside the exe on Windows) |

Each race is handed to Boss Rally (`host_race.h`,
`tgrally/src/racing/handoff.c`, `brally/platform/common/race_handoff.c`). There
is no loading screen: the track is loaded in the race's first frames (under a
tenth of a second), which fade in from black (`br_boot.c`, its loading state);
the seconds before the start are the race's own fly-by and countdown. Boss
Rally's replay after a finish is not run (`race_handoff.c`): the race goes back
to the menus that started it.

**Attract demos.** Any key or controller button leaves one, to the main menu.
A press while a demo is still on its way counts too: in the title's fade-out
it goes to the main menu as the rest of the title does (`credits.c`, a
patch: the cartridge stopped reading the pads there), and while Boss Rally
starts up or loads the demo, the demo is left before it shows
(`race_handoff.c`, the presses counted in `platform/mux.c`).

**Pause screen.** Escape, or any controller's Menu button, opens it over
either game, in Top Gear Rally's menus or in a race, and shuts it again
(`platform/pause.c`); the games' own pauses are not used. The game under it is
held: Top Gear Rally's game thread does nothing of the game's (its sound runs
on), Boss Rally's race does nothing and its clock stands still
(`br_os_clock_hold`), so it goes on exactly where it stood. Behind the panel
the game's last picture stands blurred and darkened, made on the GPU in the
one picture after the screen opens: the picture made a fraction of its size
(each small pixel the mean of the square under it), blurred across and down by
a Gaussian there, and grown back over the window from its four nearest small
pixels; the Gaussian is Stunt Race FX's pause screen's, 3/224 of the picture's
height (`platform/overlay.h`). One module an API serves both games'
renderers: `ov_metal.m`, `ov_vulkan.c` (its shaders `ov_shaders/`, built into
`ov_vk_spv.h`), `ov_gl.c`. The panel is drawn on the CPU in Top Gear Rally's
own letters and colours, its fonts read from the cartridge (`platform/ui.c`,
`tgrally/platform/os/rmfont.c`), 640 x 480 of its own pixels laid on at a whole
number of window pixels to one where the window allows (two at 1080p).

Its rows: Resume; Controls and Graphics (pages of their own, below);
Music Volume and Sound Volume, 0 to 10 (Top Gear Rally's own steps, Boss
Rally's CD and effects a tenth a step); Soundtrack, USA, Japan or PC; Units,
mph or km/h (both games' speeds); Restart Race and Quit Race in a race (a
restart leaves the race and starts it again from the grid, as it was set up,
without going back to the menus) and Quit Game (not on the iPhone), each asked
once more. Up and down move, left and right change a
value, Return or a controller's bottom face button chooses, Backspace or its
right face button goes back. What the screen took is held back from the game
until let go. The Graphics page has Full Screen (not on the iPhone), Show FPS,
FPS Cap, HUD Size and Anti-Aliasing. The choices are kept (`platform/options.c`, `remaster.cfg` in
the save folder; `RM_OPT_<NAME>=N` sets one for a check):

| option | choices | default |
|---|---|---|
| Full Screen | the window fills its screen, or not; a switch by the system's own keys is kept too | On |
| Show FPS | the frames a second at the bottom centre, in either game | Off |
| FPS Cap | Off, 30, 60, 75, 90, 120, 144, 165 or 240: the most frames a second shown, in the menus and in a race (`platform/pace.c`); Off shows as many as the display takes. The game's own speed is the same at any | Off |
| HUD Size | 80% to 150%: a race's HUD and mirror, each piece from the edge or the centre it sits at and no larger than its view holds (`br_gfx.c`); not with the split screen one above the other | 100% |
| Anti-Aliasing | a race drawn at twice the window's pixels each way and brought down four to one (`brr_rec.h`, `brrec_target_size`): four times the pixels to draw | Off |
| Music Volume, Sound Volume | 0 .. 10 | 10, 10 (the USA cartridge's) |
| Soundtrack | USA: Top Gear Rally's pieces with the USA cartridge's front-end tune; Japan: the same with Japan's; PC: Boss Rally's CD | USA |
| Units | mph or km/h | mph (the USA cartridge's) |

Widescreen, View Distance and the menus are no longer choices: a race and the
menus always fill the window, a race always sees the whole world (Unlimited),
and the menus are always Top Gear Rally's (USA). Past where the original's
view ended (400; a split view 0.65 of it, the mirror 0.3), scenery the
original never showed fades into the sky behind it, gone at four times that
distance (1600): the track's far pieces were built only to be seen near
(`brally/platform/common/br_gfx.c`, `fade`; every renderer's shader).

**The road.** The original rounds every corner it draws to a quarter of a pixel
of its 640x480, which at a modern resolution is most of a pixel: enough to open
hairlines between the track's pieces. Remastered rounds to 1/256
(`brally/include/rm_snap.h`).

**The sky.** Boss Rally's sky is a ring of small panels whose edges do not
quite meet; the original's 640x480 in 16-bit colour hid the steps, a modern
resolution shows every edge. At a track's load the ring is laid out as one
picture around the camera from the textures the game draws, and solved again
from its own gradients so the panel edges are gone (`brally/platform/common/
rm_sky.c`); the ring's triangles draw from that picture instead of their
panels (`br_gfx.c`). The geometry and the caps above and below are the
game's own.

**Regions.** Remastered builds Top Gear Rally twice: from the USA cartridge
and from Japan's (`link.sh`: the second library's entry points `tgrp_*`,
`platform/rm_tgrp.h`; it needs both ROMs). Menus TGR (PAL/Japan) is Japan's:
its title (the start screen, as Japan has it), its pictures, its cars' real
liveries, its Load/Save with the cartridge's EEPROM (Game Pak) rows beside
the Controller Pak's. Its text is English: where Japan's screens print
Japanese the library is built with Europe's English (`TGR_RM_EN`: the text
arms of Japan's source take Europe's, layout and all), but for the weather
symbols beside a course's name, which are pictures. The two libraries keep
their own state (every file built `-fno-common`, so no variable is shared at
the link) and one Controller Pak file, with one set of notes, the USA's (Japan's
move across when the pak is read): each reads it again when the other has
written it (`platform/os/si.c`, `pak_fresh`). Each library carries what it
takes from the other cartridge at ROM 0x800000 (`tools/regionextras.py`): its
front-end tune, and its cars: Japan's cartridge paints every car but the CUPRA
its own way (its liveries), and replaced Type-RS, Type-M3 and the Helmet with
Type-PJ, Type-TR and Type-MN; Remastered offers both versions of each car
as one car, unlocked with this cartridge's (`tgrally/src/menus/rmregion.c`):
left and right step the cars, up and down turn a pair to its other version (a
line under the car says which, naming the player's controls), and the version
last chosen is kept for the next pair. They race as Boss Rally's own (its cars
3, 6 and 9, and 13, 14 and 15). The other cars it has once, in the USA's
livery, so each race takes the player's car as it is painted (`host_race.h`,
`HostCarPaint`): its colour always, over Boss Rally's own textures, and its
textures too where Boss Rally has none like them, Japan's liveries and the
decals loaded on the car select (`rmregion.c`, `rm_car_paint`). Those go into
the car's file as it is read (`race_handoff.c`, `br_race_paint`), the two
games' models being the same part for part. The end-of-season ceremony shows the
player's car the same way. Boss Rally's own menus do the same on Car
Setup (`brally/src/core/menus/rm_carversion.cpp`): the CAR row steps the cars
with each pair as one, and a VERSION row under it says USA or JAPAN and turns
to the other, each version unlocked as Boss Rally unlocks it.

**One save.** The app has one save across Boss Rally and both Top Gear Rally
menus (`platform/progress.c`, `progress.sav` in the save folder). What is open,
cars, courses and weather: every menu frame each game merges its own there and
takes the rest back (`tgrally/src/menus/rmprogress.c`, `race_handoff.c`). A pair
is one car here too: either version opens both. The championship: the two games'
are the same six rounds, with the same races, points, courses and weather, and
the season block goes between them as it changes, so it stands where it was in
whichever menus come next. Boss Rally reads it as its own: `AutoSave.brf` is
written anew when the save has moved on elsewhere, and continuing there
continues the one championship; its own autosave after a race joins the save.
Saves made before it join once, the first time the pak is read, the furthest
season standing for the championship.

**Cheats.** Europe's and Japan's two, in both libraries and on the first
player's controls (above all what each N64 button does): on the main menu,
Gear Up and Gear Down held and Change View pressed three times opens every
car, course and weather (`tgrally/platform/os/rmcheat.c`); in a race, Gear Up,
Gear Up, Steer Right, Accelerate, Change View, Steer Right finishes it there,
the first player first and the second second (`race_handoff.c`, `finish_now`).

**No pak warning.** The cartridge's WARNING screen at boot (no controller, no
Controller Pak, a pak holding other games' notes) is not run: the pak is a
file and the app has its own saves. The pak is still opened and read at boot
as the cartridge does it (`src/drawing/frameloop.c`, `BrBootCheck`, a patch).

**Start screen.** The three games' logos side by side: Top Gear Rally's Japanese logo (the Japanese cartridge's title
picture, carried in the USA library's extras: `tools/regionextras.py`, and
the first launch's `ports/setup/core/disc.c`), its USA logo (the cartridge's own title card, as high
as Boss Rally's logo, its backdrop clipped to its letters) and Boss Rally's (the
disc's `Title.BMP` above its copyright line, read at start:
`platform/brlogo.c`), the two pictures coming on as the USA logo lands
(`tgrally/src/menus/rmtitle.c`). The row is wider than 4:3, so the side logos
reach into a wide window's sides (a 4:3 window cuts their outer edges).

**Main menu.** Titled RALLY REMASTERED. Championship, Arcade, Time Attack, Practice, Paint Shop,
Saves (the cartridge's Load/Save row, its icon kept) and Network Play; no Options and no Quit,
both the pause screen's (`tgrally/src/menus/rmmainmenu.c`). The cartridge's
prompts to save to the Controller Pak (after a round, after a ghost) are gone:
the championship is kept as it goes (One save, above).

**Saves.** Ten slots, each the whole of the one save at a moment
(`platform/saves.c`: `save_00.sav` .. `save_09.sav` in the save folder, each
hashed, a file not whole shown as unreadable and never loaded). Their screen is
a carousel of the game's own, as its options screen's
(`tgrally/src/menus/rmsaves.c`): a slot an item, its icon the course its
championship is on (its round's race, mirrored in a mirrored season: the course
menu's own model, turning on the disc), its caption the slot (SLOT n), and under
it in white the season and round and when it was saved, or EMPTY (no icon). A on an empty slot
saves there; on a used one it offers Load, Overwrite and Delete, each asked
once more, the ring held while asking; B goes back. A load puts the saved game
in for both games at once (`progress.c`, `rm_progress_blob_put`).

**Network play.** Up to four players, each on their own machine, on one network
or, on iPhones, from phone to phone without one. Network Play asks Host Game or
Find Game; then comes the lobby (`tgrally/src/menus/rmnetwork.c`): what is raced, the players with the
colour of their cars, and the rows Ready, Start Race (the host's, once two or
more are there and all are ready), Car (the game's own car select: a player
chooses one here and can not be ready without; another at any time until the race
starts), Track (the host's, until then too: the game's own course
and weather screens, the laps with up and down; everybody is ready anew after it), Catch-Up (the host's: the cars
behind get more power, as in the split screen's races), Name and Leave Game.
After a race come the results, then the lobby again. Any machine plays with any
other of the same version. A car's colour goes over the network; its textures
(Japan's liveries, loaded decals) do not, so only its own player sees those.

Only the controls travel (`platform/net/`, `rm_net.h`): every machine drives all
the cars itself, tick by tick, guesses the controls that have not come yet to go
on as they were, and drives the ticks again where a guess was wrong
(`brally/platform/common/race_net.c`: a moment of the race is kept for each of
the last 64 ticks). A correction eases in on the screen instead of jumping. The
host has the last word on everybody's controls, and tells how its cars stand
every 32 ticks; a guest whose cars stand elsewhere takes the host's. So that the
same ticks give the same cars on every system, the race's sines and powers are
`race_net.c`'s own while it runs (a system's differ in the last bit), and
nothing of the machine's, not its clock nor its kind of pad, is read in a tick.

The race is not held under the pause screen: it goes on, this car with nobody at
the wheel. Restart Race is not offered; Quit Race is the host's and sends
everybody back to the lobby, a guest has Leave Game. A car whose player leaves,
or is not heard of for five seconds, fades from the road. The others have a
minute once the first car is home. No records, no season and no ghost come of a
network race.

On a network it is UDP, from port 47720 up (`net_sock.c`; the packets are
`net_session.c`'s and `net_input.c`'s). From phone to phone it goes by Bluetooth
(`near_ios.m`) and by Apple's Wi-Fi between two devices (`direct_ios.m`).
The player's name is kept in `player.cfg` in the save folder.
For a check, `RM_NETLOG=1` prints each compared tick's number and the cars'
places, the same on every machine, and `RM_NETLAG="40 15 3"` holds what is sent
back by 40 ms, up to 15 more, and loses 3 in 100.

**Two players.** The 1P/2P screen offers two players on a desktop (a keyboard
is there; the iPhone has no 1P/2P screen: Arcade and Practice go straight to
the course select with one player), and the race goes to
Boss Rally's engine split screen. In a 4:3 window the two views sit one above
the other with the HUD beside them, as the N64 lays them out; with Widescreen
on they sit side by side, each filling its half, each with its own HUD
(`br_framebegin.c`, `br_framedrive.c`, `br_gfx.c`: the HUD's draws for a view are
marked in the display list, `race_pads.c`, and placed in that view). Both views
draw the sky, where the original filled them flat (black under a clear sky).
`race_pads.c` keeps the second view's record beside each frame's snapshot,
which held one; Boss Rally's own PC game never raced two people on one screen.
Each player drives their own car with their own transmission, tyres and
suspension, chosen on Top Gear Rally's set-up screens. Both outcomes come back
to the results.

**Controls.** Each player sets what the car does, on the pause screen's
Controls page (`platform/pause.c`, `platform/controls.c`, `controls.cfg`):
Accelerate, Brake, Reverse, Steer Left and Right, Gear Up and Down, Change View,
Reset Car (the race's own reset of a stuck car, `race_pads.c`) and Horn
(each player's own car's; the PC game sounded it from Shift for every car), each a key
and a controller button, chosen by choosing the cell and pressing the new one
(a key or button another action had goes to none; Escape or Menu cancels),
Defaults putting the player's back. Nothing else is mappable: the menus move
and choose by their own keys (the arrows, Return and Backspace; any
controller's d-pad or stick, bottom and right face buttons), the pause screen
opens by Escape and Menu, and Up, Down, Start, Z and the C buttons are bound to
nothing (in Top Gear Rally's menus Z only repeats A; the C buttons, the paint
shop's d-pad and the car select's colour, are the first player's right stick:
held left, up or right for red, green or blue, with up and down to change it,
and the race shows the colour). A second player
without a controller moves through the menus with their steering and gear keys,
chooses with Accelerate and goes back with Brake. Defaults: player 1 Z
accelerates, X brakes, C reverses, the arrows steer, W and Q change gear, I the
view, Backspace resets the car, Left Shift the horn; player 2 A, S and D, F and
H steer, R and E gears, V the view, Y resets, G the horn; on a controller A (cross) accelerates, B (circle)
brakes, X reverses, the d-pad steers, RB and LB change gear, Y the view, View
resets, the left stick pressed in the horn. A controller's triggers are pedals
beside those buttons: the right accelerates and the left brakes by how far each
is pressed (`rm_player_pedals`), unless the player gives the trigger to an
action; Accelerate or Brake set to a trigger reads it so too. The engine had the
gas by degrees, for a joystick's axis (`br_race_pad_mode`); its brake was on or
off, and now takes its part of the speed and of the grip (`br_ctlinput.c`,
`br_cardrive.c`), a key, a button or the whole trigger braking as it always did.
The touch controls are on or off. A file of older defaults (before version 3) is set aside for these.
On the car select left and right step through every car of both cartridges,
Japan's Type-PJ, Type-TR and Type-MN beside the cars they replaced, each
unlocked with it (`rmregion.c`, `rm_car_step`); a car Japan's cartridge only
paints its own way is one car, and up and down change its livery between the
USA's and Japan's, as the season screen's laps do: the title names it
(TYPE-CE: JAPAN) and a line below the car says to push up or down to change
the livery (`rm_car_livery`). The livery chosen stays for the next car.

**Players' controllers.** The pads are the players' in the order they were
connected: the first connected that is still there is player 1's, the next
player 2's, on every host (on a Mac too, where the GameController framework's
current controller is the one touched last, which would swap two players at a
press: `host_macos.m`, `pads_in_order`; on Windows and Linux SDL's gamepads,
`host/sdl/sdl_pads.c`; on the iPhone player 1 is the touch controls and the
first game controller player 2's). A second pad plugged in is player 2's at
once. For three seconds whenever a controller comes or goes (not at start-up:
the pads there in the first two seconds are taken as they are), the top left of
the screen says whose is which: PLAYER 1: and the first pad's
name as its maker gives it (KEYBOARD without one, TOUCH on the iPhone), and
PLAYER 2: and the second's while there is one (`platform/controls.c`,
`rm_pad_banner`), on a black strip, in the lettering of whichever screen is up:
Top Gear Rally's menus (`frameloop.c`), Boss Rally's races under the lap
counter and its menus (`pause_options.c`). `RM_LOG=1` prints each change and
when the lines go; on the headless host `BR_PAD_NAMES="A,B"` names two pads and
`BR_PAD_NAMES_LATER="S:A[,B]"` changes them S seconds in (a check).

**Prompts.** Every button the screens show is the first player's own: the
foot of a menu and a popup's buttons draw the cartridge's own kind of button
(round, A blue and B green, lit from the upper left as its pictures are,
measured from them; longer with round ends for a longer name) naming the key,
or the pad button when a pad was used last, and a line that says "press A"
names it too
(`tgrally/src/menus/rmprompt.c`; Boss Rally's "Press ESC to exit" the same).
On the iPhone the prompts are touch's: the words are buttons to tap, a line
says tap or swipe (`RM_PROMPT=key|pad|touch` for a check). In a race Change View
steps through the views from the one on the screen: the car's own (where a race
starts), the chase view, then (one player on the screen) the bonnet, and round
again (`race_pads.c`).

**Rumble.** Each player's pad shakes as Top Gear Rally's Rumble Pak did, in
Boss Rally's races too (`brally/platform/common/rm_rumble.c`). Boss Rally's
sound step is Top Gear Rally's carried to the PC: it still starts the surface
impacts' effects into Top Gear Rally's per-player pulse state, and its three
knocks (two cars colliding, the body's hardest hit, a wheel landing) are the
same bytes on the car, written with the same values. The sound step starts
Top Gear Rally's three knock effects there, and a thread runs
`BrRumbleUpdate`'s pulses every 10 ms, the tick of the mixer timer that ran
them on the N64: so many hundredths of a second on, so many off. Paused, in a
replay or the attract demos, in the season's ceremony and out of a race the
motors are off. The motor is the pad's heavy one at full strength, on or off
(SDL 3's gamepads on Windows and Linux, Core Haptics on the Mac and the iPhone); on the iPhone the
touch controls have none, so only a game controller rumbles.

The window opens at 16:9 with Widescreen on and takes any shape the player
gives it; the games' wishes to lock its shape are not passed on. Nothing
switches on Tab.

**Music.** The N64's: Top Gear Rally's pieces, its title piece in the menus
and the course's under a race, its whole output raised 15.1 dB (x5.70) to
the PC's loudness (its five race pieces measured -30.6 LUFS by their
energy's mean, Boss Rally's eleven race tracks -15.5; the loudest piece then
peaks at -2.1 dBFS) and, under a race, following Boss Rally's music volume.
The PC's: Boss Rally's CD, its front end's track behind Top Gear Rally's
menus (Boss Rally boots behind them at launch, its effects silent there) and
the race's own pick under a race. A change crossfades over half a second; a
limiter holds the sum under full scale (`platform/mux.c`).

**Paint shop.** The mouse works it beside the pad, and on the iPhone a
finger (`tgrally/src/menus/rmpaintptr.c`, the pointer in
`tgrally/platform/os/touch.c`). The cursor goes where the pointer is (the
stick still moves it); the left button or the finger is A and the right
button B, given to the game's pad record with the cursor already placed, so
a click acts where it lands, and a press the game has acted on is not given
again until the button comes up. The brush paints while held, every texel on
the way however fast it moves; the line, rectangle and oval tools take two
clicks as before or a drag (the button coming up is the second click); B on
the decal picks the colour under it and elsewhere cancels. In a popup a
click chooses a choice and a second click on the chosen one takes it, the A
and B button pictures (with their words) are those buttons, the right button
is B, and the colour mixer's bars are dragged. On the iPhone a finger
presses after 60 ms or once it moves, so a second finger first makes a
two-finger tap: B where the first landed. `RM_POINTER=F:u,v,b;...` plays
the pointer in headless (u, v fractions of the screen, b the buttons, from
retrace F), `RM_PAINTLOG=1` logs each paint shop frame and `RM_PAINTDUMP=F`
prints the decal's texels; `tools/paintcheck.py` drives a brush stroke, a
dragged line, a style popup, B, the mixer and a pad-only session with them
and checks the texels and the state against the shop's own geometry.

One game is in front at a time (`mux_front`): the keys, the mouse and the
pad are its, and only it draws. Top Gear Rally's window loop drains the real
event queue and passes on what belongs to Boss Rally; keys held when a game
leaves the front go up for it. The sound is one output at Top Gear Rally's
rate: its music plays on under a Boss Rally race and Boss Rally's effects are
added, resampled. On Windows Boss Rally draws into a child window over the
client area while it is in front (a swapchain owns the window it presents
to); on macOS both draw into the window's Metal layer.

Saves: a release keeps them with the game (`release/README.md`); a
development build in `Application Support/Top Gear Rally Remastered` on
macOS or `%APPDATA%\Top Gear Rally Remastered`; the iPhone app in its own
storage. Boss Rally's are in its `Boss Rally` folder there. Boss Rally's data is built in (`BRGlide.dll`'s, `DLL`)
and its data track is the CD root (`BR_CDROOT`, else
`reference/brally/data/disc`, else the app's `disc`).

## Building

```sh
HOST=macos RENDER=metal ports/remastered/link.sh          # build/remastered/macos-metal/remastered
ports/remastered/package_app.sh                           # ... /Top Gear Rally Remastered.app
CC=ports/brally/tools/wincc.sh HOST=windows RENDER=d3d ports/remastered/link.sh
                                                          # build/remastered/windows-d3d/remastered.exe
                                                          # (Direct3D 12, else 11; D3D_API=11|12 picks)
CC=ports/brally/tools/linuxcc.sh HOST=linux RENDER=vulkan ports/remastered/link.sh
                                                          # build/remastered/linux-vulkan/remastered
                                                          # (LINUX_ARCH=arm64: for 64-bit ARM; give it its own OUT)
HOST=null ports/remastered/link.sh                        # headless
ports/remastered/ios/build.sh [--sim] [--install [--device ID]]
                                                          # build/remastered/ios-metal (ios-sim-metal)
ports/remastered/android/package.sh [--arch arm64|x86_64] # build/remastered/android-ABI/Top Gear Rally Remastered.apk
```

Check of the whole round trip, headless: Top Gear Rally's script starts a
Championship round, Boss Rally's autopilot drives it, and `RM_LOG=1` prints each
race handed over and the outcome that came back. (Most of the N64 scripts do not
reach the race they name here: the app's menus run to other timings, so their
timed presses land elsewhere, often in Practice, which never finishes.)
`RM_SCANS=F:S,...` holds key S (a scan code, hex) for four frames at frame F of a
scripted run (the Controls screen's checks).

```sh
RM_LOG=1 BR_HANDOFF_AUTOPILOT=1 build/remastered/null-null/remastered --headless \
    --frames 100000000 --script tools/tgrally/n64box_scripts/champ_race.txt
```

## Android

`android/package.sh [--arch arm64|x86_64] [--bin FILE] [--debuggable] [--no-build]`
builds `libremastered.so` (`link.sh`, `HOST=android`, through `ports/brally/tools/androidcc.sh`:
the NDK's clang, Android 8 or later), packs it with the data, the CD music and the
activity, and signs it with a key kept in `build/remastered/android-debug.keystore`. It needs the
Android SDK with its NDK, a JDK, and SDL 3 (`tools/toolchains/android/setup.sh`).
`--release` makes the package a release ships: no data in it; the player's own copies are asked for on the first launch (`SetupActivity.java`).

The activity is SDL's (its input, controllers and sound) with the game's own over it
(`android/java`: the buttons and the fingers); the picture is Vulkan
(`android/host_android.c`). The two games draw into one window by turns, and Android gives a window to one
Vulkan surface at a time, so each lets its own go before the other draws. The games are landscape only,
with touch as on the iPhone (below).

## The iPhone

`ios/build.sh [--rom FILE] [--bin FILE] [--sim] [--install [--device ID]]`
builds `libgames.a` (`link.sh`, `HOST=ios`: both games, the multiplexer and
the process as `rm_main`), puts Boss Rally's data track in the app as
`Resources/disc` and the icon in its asset catalog, generates the Xcode project
with xcodegen into `build/remastered/ios-metal` and signs it (`--sim`: a
Simulator build; `--install` puts it on the first paired iPhone). It replaced
`ports/tgrally/ios` (the same bundle identifier, so it installs over it).
It runs on the iPhone and the iPad. Landscape only; the games draw into the
whole screen, clear of the iPhone's sensor housing at the sides, whatever its
shape (Remastered: a race fills it, its camera widened or heightened to the
shape, menus fill it around their 4:3). Touch drives the game
in front (`mux_front_game`), and the fingers on the glass are let go when the
other comes in front. The iPhone and Android do the same things: each draws
its buttons and counts its fingers (`ios/Sources/TouchPad.swift`,
`android/java`), and what they mean is decided once (`platform/mux.c`,
`rm_touch_state` and what follows it):

| | |
|---|---|
| in a race | a finger right of the brake zone holds the accelerator; sideways steers (full lock 90 points either way, the neutral point sliding with the finger past it), a wheel drawn under the finger turning with it; lift to coast. A finger on the left 30% of the screen (a pedal is drawn there) brakes and, the car stopped, reverses; it lets the accelerator go while held. In Boss Rally's races it is that game's reverse (the gamepad's button 2), which drives backwards at any speed, slowing the car first; in this game's own it is B until the car is below 3 km/h (`tgr_race_speed`), then A with the stick pulled back (this game reverses only from first gear) |
| the pause button (two bars) | opens the pause screen and shuts it: at the top centre in a race, at the top right in the menus and over the pause screen. Not in the paint shop or a demo |
| the back button (an arrow, top left) | goes back a page, wherever there is one to go back to: the same as Go Back. Android's own Back does the same, and where there is nothing to go back to it opens the pause screen |
| pause screen | tap a row to choose it, a volume where on its bar it should be, the arrows either side of FPS Cap and HUD Size to step them (`pause.c`, `rm_pause_touch`) |
| demo | a tap leaves it |
| paint shop | the finger is the pointer: the cursor where it is, held it is A (paint, drag out a line or a shape, tap a tool, a colour or a popup's choice); a two-finger tap is B where the first finger landed |
| menus | tap an item: the carousel's arrows step it, the item between them is A, a list row moves the cursor there and chooses it, the button prompts (Select, Go Back, OK, Cancel, Exit) press their button (`rmprompt.c` names the two it draws itself as targets, `tgr_touch_button`); a tap on a screen with nothing to choose is A. Swipe: the content follows the finger (left brings on the next item, up the row below); a value row (a volume) goes up with the finger |
| anywhere | two-finger tap: the pause button; three-finger tap: the sound's low-pass filter, off / 8 / 7 / 6 / 5 kHz (5 at first, kept between runs; `TGR_AUDIO_LOWPASS=Hz` on the desktop) |

The menus name
their tap targets as they draw (`ports/tgrally/platform/os/touch.c`);
`TGR_TOUCHLOG=1` logs each tap and what it met. The app's options (from the
first `--`) go to the process: a Simulator check runs the same round trip as
the headless one,

Frame rates: `TGR_STATS=1` and `BR_STATS=1` report each second the frames
each game drew and those the screen showed.

**60 ticks a second.** Boss Rally's races (the driving, the replays, the
demos, the ceremony) step 60 times a second where the game stepped 30
(`brally/include/rm_tick.h`, `race_handoff.c`: `RM_TICK=30` gives the game's
own, value for value). What the game wrote in terms of its 30 goes through
`rm_tick.h`: counts in ticks, shares taken each tick, steps added each tick;
its grip solver (`br_cardrive.c`), a projection sized for a 30th of a second,
runs 30 times a second as it did. A recording read from a file the game made
(the CD's intro, credits and ending, a PC ghost: "RGho") plays half a frame a
tick, blended; Remastered's own ghosts say "RG60". A network race runs at 60
too (its clock and the ticks its packets carry: `rm_ms_to_ticks`). Drawing is the game's own, a picture blended
between the last two ticks at whatever rate the display takes. Top Gear
Rally's menus run a frame a retrace (60 a second; they move by the time a
frame took, so as fast as they did at 30), and the pictures between those
frames are its display lists run again with their matrices, rectangles and
scissors blended toward the frame before (`tgrally/platform/gfx/rcp.c`,
`os/thread.c`; `RM_TWEEN=0` draws each frame once). `RM_TICK=30` runs Boss
Rally's races at the game's own 30 (a check against the original). `BR_TICKLOG=1` writes
each race tick's clock and cars, for comparing two runs.

```sh
SIMCTL_CHILD_RM_LOG=1 SIMCTL_CHILD_BR_HANDOFF_AUTOPILOT=1 xcrun simctl launch --console-pty DEVICE \
    com.strutb.tgrally --script $PWD/tools/tgrally/n64box_scripts/champ_race.txt --frames 100000000
```
