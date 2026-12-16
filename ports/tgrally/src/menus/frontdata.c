/* frontdata.c -- the front end's initialised data, natively: the menu rows
 * and the tables that list them, the tracks' rows, the pictures the paint
 * shop and the Controller Pak screens draw, and the ROM pictures.  What the
 * cartridge's .data held for them, written out per region (BR_BY_REGION: the
 * USA cartridge's value, Europe's, Japan's): ROM offsets of their files, their
 * labels and sizes.  The code fills in what is not here (an icon or a
 * picture's pixels, once loaded).
 */
#include "tgr/common.h"
#include "tgr/core.h"
#include "tgr/menu.h"
#include "tgr/image.h"
#include "tgr/romimage.h"

/* ---- the menus */

/* the car-select screen's setup choices: handling */
static MenuItem BrMenuHandling_rows[] = {
  { BR_BY_REGION("Type 1", "Type 1", "Slow"), 0, NULL, BR_BY_REGION(0x1e48d0, 0x1e2600, 0x1f60c0), BR_BY_REGION(0x1e5790, 0x1e34c0, 0x1f6f80) },
  { BR_BY_REGION("Type 2", "Type 2", "Normal"), 0, NULL, BR_BY_REGION(0x1e5790, 0x1e34c0, 0x1f6f80), BR_BY_REGION(0x1e6650, 0x1e4380, 0x1f7e40) },
  { BR_BY_REGION("Type 3", "Type 3", "Quick"), 0, NULL, BR_BY_REGION(0x1e6650, 0x1e4380, 0x1f7e40), BR_BY_REGION(0x1e7500, 0x1e5230, 0x1f8cf0) },
};
MenuItem *BrMenuHandling[4] = { &BrMenuHandling_rows[0], &BrMenuHandling_rows[1], &BrMenuHandling_rows[2], NULL };

/* transmission */
static MenuItem BrMenuTransmission_rows[] = {
  { "Manual", 0, NULL, BR_BY_REGION(0x1e7500, 0x1e5230, 0x1f8cf0), BR_BY_REGION(0x1e8250, 0x1e5f80, 0x1f9a40) },
  { "Automatic", 0, NULL, BR_BY_REGION(0x1e8250, 0x1e5f80, 0x1f9a40), BR_BY_REGION(0x1e8d70, 0x1e6aa0, 0x1fa560) },
};
MenuItem *BrMenuTransmission[3] = { &BrMenuTransmission_rows[0], &BrMenuTransmission_rows[1], NULL };

/* tyres */
static MenuItem BrMenuTyres_rows[] = {
  { BR_BY_REGION("Slippy", "Slippy", "Slip"), 0, NULL, BR_BY_REGION(0x1e8d70, 0x1e6aa0, 0x1fa560), BR_BY_REGION(0x1ea220, 0x1e7f50, 0x1fba10) },
  { "Normal", 0, NULL, BR_BY_REGION(0x1ea220, 0x1e7f50, 0x1fba10), BR_BY_REGION(0x1eb5c0, 0x1e92f0, 0x1fcdb0) },
  { BR_BY_REGION("Grippy", "Grippy", "Grip"), 0, NULL, BR_BY_REGION(0x1eb5c0, 0x1e92f0, 0x1fcdb0), BR_BY_REGION(0x1ec960, 0x1ea690, 0x1fe150) },
};
MenuItem *BrMenuTyres[4] = { &BrMenuTyres_rows[0], &BrMenuTyres_rows[1], &BrMenuTyres_rows[2], NULL };

/* suspension */
static MenuItem BrMenuSuspension_rows[] = {
  { BR_BY_REGION("Softer", "Softer", "Soft"), 0, NULL, BR_BY_REGION(0x1ec960, 0x1ea690, 0x1fe150), BR_BY_REGION(0x1ede80, 0x1ebbb0, 0x1ff670) },
  { "Normal", 0, NULL, BR_BY_REGION(0x1ede80, 0x1ebbb0, 0x1ff670), BR_BY_REGION(0x1f0040, 0x1edd70, 0x201830) },
  { BR_BY_REGION("Harder", "Harder", "Hard"), 0, NULL, BR_BY_REGION(0x1f0040, 0x1edd70, 0x201830), BR_BY_REGION(0x1f1e70, 0x1efba0, 0x203660) },
};
MenuItem *BrMenuSuspension[4] = { &BrMenuSuspension_rows[0], &BrMenuSuspension_rows[1], &BrMenuSuspension_rows[2], NULL };

/* the setup presets: the default, one loaded, a custom one */
static MenuItem BrMenuPreset_rows[] = {
  { "Default", 0, NULL, 0, 0 },
  { "Load", 0, NULL, BR_BY_REGION(0x1f6b70, 0x1f48a0, 0x208360), BR_BY_REGION(0x1f7680, 0x1f53b0, 0x208e70) },
  { "Custom", 0, NULL, 0, 0 },
};
MenuItem *BrMenuPreset[4] = { &BrMenuPreset_rows[0], &BrMenuPreset_rows[1], &BrMenuPreset_rows[2], NULL };

/* the weathers */
static MenuItem BrMenuWeather_rows[] = {
  { "Sunny", 0, NULL, BR_BY_REGION(0x1fc6f0, 0x1fa420, 0x20dee0), BR_BY_REGION(0x1fd960, 0x1fb690, 0x20f150) },
  { "Fog", 0, NULL, BR_BY_REGION(0x1fb4c0, 0x1f91f0, 0x20ccb0), BR_BY_REGION(0x1fc6f0, 0x1fa420, 0x20dee0) },
  { "Rain", 0, NULL, BR_BY_REGION(0x1f9d40, 0x1f7a70, 0x20b530), BR_BY_REGION(0x1fb4c0, 0x1f91f0, 0x20ccb0) },
  { "Snow", 0, NULL, BR_BY_REGION(0x1f8f40, 0x1f6c70, 0x20a730), BR_BY_REGION(0x1f9d40, 0x1f7a70, 0x20b530) },
  { "Night", 0, NULL, BR_BY_REGION(0x1fd960, 0x1fb690, 0x20f150), BR_BY_REGION(0x1feb90, 0x1fc8c0, 0x210380) },
};
MenuItem *BrMenuWeather[6] = { &BrMenuWeather_rows[0], &BrMenuWeather_rows[1], &BrMenuWeather_rows[2], &BrMenuWeather_rows[3], &BrMenuWeather_rows[4], NULL };

/* the main menu */
static MenuItem BrMenuMain_rows[] = {
  { "Championship", 0x20, NULL, BR_BY_REGION(0x202950, 0x200680, 0x214140), BR_BY_REGION(0x203be0, 0x201910, 0x2153d0) },
  { "Arcade", 0, NULL, BR_BY_REGION(0x203be0, 0x201910, 0x2153d0), BR_BY_REGION(0x204f60, 0x202c90, 0x216750) },
  { "Time Attack", 0x20, NULL, BR_BY_REGION(0x204f60, 0x202c90, 0x216750), BR_BY_REGION(0x205fd0, 0x203d00, 0x2177c0) },
  { "Practice", 0, NULL, BR_BY_REGION(0x205fd0, 0x203d00, 0x2177c0), BR_BY_REGION(0x206310, 0x204040, 0x217b00) },
  { "Paint Shop", 0, NULL, BR_BY_REGION(0x206310, 0x204040, 0x217b00), BR_BY_REGION(0x207ca0, 0x2059d0, 0x219490) },
  { "Load/Save", 0, NULL, BR_BY_REGION(0x1f60a0, 0x1f3dd0, 0x207890), BR_BY_REGION(0x1f6b70, 0x1f48a0, 0x208360) },
  { "Options", 0, NULL, BR_BY_REGION(0x207ca0, 0x2059d0, 0x219490), BR_BY_REGION(0x208780, 0x2064b0, 0x219f70) },
};
MenuItem *BrMenuMain[8] = { &BrMenuMain_rows[0], &BrMenuMain_rows[1], &BrMenuMain_rows[2], &BrMenuMain_rows[3], &BrMenuMain_rows[4], &BrMenuMain_rows[5], &BrMenuMain_rows[6], NULL };

/* one player or two */
static MenuItem BrMenuPlayers_rows[] = {
  { "One Player", 0x20, NULL, BR_BY_REGION(0x208780, 0x2064b0, 0x219f70), BR_BY_REGION(0x209590, 0x2072c0, 0x21ad80) },
  { "Two Players", 8, NULL, BR_BY_REGION(0x209590, 0x2072c0, 0x21ad80), BR_BY_REGION(0x20ae20, 0x208b50, 0x21c610) },
};
MenuItem *BrMenuPlayers[3] = { &BrMenuPlayers_rows[0], &BrMenuPlayers_rows[1], NULL };

/* the options screen: Europe and Japan have no Save and Load Configuration rows */
MenuItem BrOptionRows[] = {
  { "BGM", 0x43, NULL, BR_BY_REGION(0x1feb90, 0x1fc8c0, 0x210380), BR_BY_REGION(0x1ff680, 0x1fd3b0, 0x210e70) },
  { "SFX", 0x43, NULL, BR_BY_REGION(0x200270, 0x1fdfa0, 0x211a60), BR_BY_REGION(0x201270, 0x1fefa0, 0x212a60) },
  { "Units", 3, NULL, BR_BY_REGION(0x201270, 0x1fefa0, 0x212a60), BR_BY_REGION(0x201a00, 0x1ff730, 0x2131f0) },
  { "Controller Configuration", 0, NULL, BR_BY_REGION(0x1f4450, 0x1f2180, 0x205c40), BR_BY_REGION(0x1f60a0, 0x1f3dd0, 0x207890) },
#if !TGR_REGION_EUR && !TGR_REGION_JPN
  { "Save Configuration", 2, NULL, 0x1f7680, 0x1f8190 },
  { "Load Configuration", 2, NULL, 0x1f6b70, 0x1f7680 },
#endif
  { "Credits", 0, NULL, BR_BY_REGION(0x1ff680, 0x1fd3b0, 0x210e70), BR_BY_REGION(0x200270, 0x1fdfa0, 0x211a60) },
};
MenuItem *BrMenuOptions[8] = {
  &BrOptionRows[0], &BrOptionRows[1], &BrOptionRows[2], &BrOptionRows[3],
#if TGR_REGION_EUR || TGR_REGION_JPN
  &BrOptionRows[4], NULL, NULL, NULL
#else
  &BrOptionRows[4], &BrOptionRows[5], &BrOptionRows[6], NULL
#endif
};

/* the controller screen: the four layouts and, in all but Europe, the steering wheel */
static MenuItem BrMenuControllers_rows[] = {
  { "TYPE A", 4, NULL, BR_BY_REGION(0x1f4450, 0x1f2180, 0x205c40), BR_BY_REGION(0x1f60a0, 0x1f3dd0, 0x207890) },
  { "TYPE B", 4, NULL, BR_BY_REGION(0x1f4450, 0x1f2180, 0x205c40), BR_BY_REGION(0x1f60a0, 0x1f3dd0, 0x207890) },
  { "TYPE C", 4, NULL, BR_BY_REGION(0x1f4450, 0x1f2180, 0x205c40), BR_BY_REGION(0x1f60a0, 0x1f3dd0, 0x207890) },
  { "TYPE D", 4, NULL, BR_BY_REGION(0x1f4450, 0x1f2180, 0x205c40), BR_BY_REGION(0x1f60a0, 0x1f3dd0, 0x207890) },
#if !TGR_REGION_EUR
  { "STEERING WHEEL", 4, NULL, BR_BY_REGION(0x1f1e70, 0x1f1e70, 0x203660), BR_BY_REGION(0x1f4450, 0x1f4450, 0x205c40) },
#endif
};
MenuItem *BrMenuControllers[6] = {
  &BrMenuControllers_rows[0], &BrMenuControllers_rows[1], &BrMenuControllers_rows[2], &BrMenuControllers_rows[3],
#if TGR_REGION_EUR
  NULL, NULL
#else
  &BrMenuControllers_rows[4], NULL
#endif
};

/* ---- the tracks (menu row, ROM ranges, awards) */

BrTrack BrTracks[14] = {
  { { "Desert", 0, NULL, BR_BY_REGION(0x20ae20, 0x208b50, 0x21c610), BR_BY_REGION(0x20cd40, 0x20aa70, 0x21e530) },
    BR_BY_REGION(0x211c10, 0x20f940, 0x223400), BR_BY_REGION(0x2fff90, 0x2fdcc0, 0x311780), BR_BY_REGION(0x2fff90, 0x2fdcc0, 0x311780), BR_BY_REGION(0x300230, 0x2fdf60, 0x311a20), BR_BY_REGION(0x300230, 0x2fdf60, 0x311a20), BR_BY_REGION(0x300500, 0x2fe230, 0x311cf0),
    { { { 57.0f, 22.0f, 22.0f, 22.0f, 22.0f, 22.0f, 60.0f }, { 57.0f, 24.0f, 22.0f, 22.0f, 22.0f, 22.0f, 60.0f }, { 57.0f, 25.0f, 23.0f, 23.0f, 23.0f, 23.0f, 60.0f } },
      { { 57.0f, 22.0f, 21.0f, 22.0f, 21.0f, 16.0f, 60.0f }, { 57.0f, 24.0f, 21.0f, 22.0f, 21.0f, 16.0f, 60.0f }, { 57.0f, 25.0f, 22.0f, 23.0f, 22.0f, 17.0f, 60.0f } },
      { { 33.0f, 27.0f, 22.0f, 22.0f, 19.0f, 18.0f, 40.0f }, { 33.0f, 27.0f, 24.0f, 24.0f, 20.0f, 18.0f, 40.0f }, { 33.0f, 30.0f, 27.0f, 27.0f, 22.0f, 19.0f, 40.0f } },
      { { 33.0f, 27.0f, 22.0f, 21.0f, 19.0f, 18.0f, 40.0f }, { 33.0f, 27.0f, 24.0f, 21.0f, 19.0f, 18.0f, 40.0f }, { 33.0f, 30.0f, 27.0f, 24.0f, 22.0f, 21.0f, 40.0f } } } },
  { { "Mountain", 0, NULL, BR_BY_REGION(0x20cd40, 0x20aa70, 0x21e530), BR_BY_REGION(0x20e380, 0x20c0b0, 0x21fb70) },
    BR_BY_REGION(0x300500, 0x2fe230, 0x311cf0), BR_BY_REGION(0x3d2af0, 0x3d0820, 0x3e42e0), BR_BY_REGION(0x3d2af0, 0x3d0820, 0x3e42e0), BR_BY_REGION(0x3d2d80, 0x3d0ab0, 0x3e4570), BR_BY_REGION(0x3d2d80, 0x3d0ab0, 0x3e4570), BR_BY_REGION(0x3d3050, 0x3d0d80, 0x3e4840),
    { { { 87.0f, 24.0f, 19.0f, 19.0f, 19.0f, 14.0f, 90.0f }, { 87.0f, 26.0f, 21.0f, 21.0f, 21.0f, 14.0f, 90.0f }, { 87.0f, 31.0f, 26.0f, 26.0f, 26.0f, 20.0f, 90.0f } },
      { { 83.0f, 18.0f, 18.0f, 18.0f, 18.0f, 14.0f, 90.0f }, { 83.0f, 20.0f, 20.0f, 19.0f, 19.0f, 15.0f, 90.0f }, { 83.0f, 25.0f, 25.0f, 24.0f, 24.0f, 20.0f, 90.0f } },
      { { 45.0f, 29.0f, 27.0f, 20.0f, 19.0f, 12.0f, 50.0f }, { 45.0f, 30.0f, 28.0f, 21.0f, 20.0f, 11.0f, 50.0f }, { 55.0f, 34.0f, 32.0f, 25.0f, 26.0f, 15.0f, 60.0f } },
      { { 45.0f, 28.0f, 25.0f, 19.0f, 18.0f, 11.0f, 50.0f }, { 45.0f, 28.0f, 27.0f, 19.0f, 17.0f, 10.0f, 50.0f }, { 55.0f, 31.0f, 30.0f, 22.0f, 20.0f, 10.0f, 60.0f } } } },
  { { "Coastline", 0, NULL, BR_BY_REGION(0x20faa0, 0x20d7d0, 0x221290), BR_BY_REGION(0x210e50, 0x20eb80, 0x222640) },
    BR_BY_REGION(0x3d3050, 0x3d0d80, 0x3e4840), BR_BY_REGION(0x550c50, 0x54e980, 0x562440), BR_BY_REGION(0x550c50, 0x54e980, 0x562440), BR_BY_REGION(0x550eb0, 0x54ebe0, 0x5626a0), BR_BY_REGION(0x550eb0, 0x54ebe0, 0x5626a0), BR_BY_REGION(0x551180, 0x54eeb0, 0x562970),
    { { { 47.0f, 17.0f, 17.0f, 17.0f, 17.0f, 17.0f, 50.0f }, { 47.0f, 18.0f, 18.0f, 17.0f, 17.0f, 17.0f, 50.0f }, { 47.0f, 20.0f, 20.0f, 19.0f, 19.0f, 17.0f, 50.0f } },
      { { 45.0f, 14.0f, 13.0f, 13.0f, 13.0f, 13.0f, 50.0f }, { 45.0f, 15.0f, 14.0f, 13.0f, 13.0f, 13.0f, 50.0f }, { 45.0f, 17.0f, 16.0f, 15.0f, 15.0f, 15.0f, 50.0f } },
      { { 30.0f, 14.0f, 13.0f, 13.0f, 12.0f, 11.0f, 40.0f }, { 30.0f, 16.0f, 14.0f, 13.0f, 12.0f, 11.0f, 40.0f }, { 30.0f, 18.0f, 16.0f, 15.0f, 14.0f, 13.0f, 40.0f } },
      { { 30.0f, 13.0f, 13.0f, 12.0f, 12.0f, 11.0f, 40.0f }, { 30.0f, 14.0f, 14.0f, 12.0f, 12.0f, 11.0f, 40.0f }, { 30.0f, 16.0f, 16.0f, 14.0f, 14.0f, 14.0f, 40.0f } } } },
  { { "Strip Mine", 0, NULL, BR_BY_REGION(0x20e380, 0x20c0b0, 0x21fb70), BR_BY_REGION(0x20faa0, 0x20d7d0, 0x221290) },
    BR_BY_REGION(0x551180, 0x54eeb0, 0x562970), BR_BY_REGION(0x65bbe0, 0x659910, 0x66d3d0), BR_BY_REGION(0x65bbe0, 0x659910, 0x66d3d0), BR_BY_REGION(0x65be70, 0x659ba0, 0x66d660), BR_BY_REGION(0x65be70, 0x659ba0, 0x66d660), BR_BY_REGION(0x65c140, 0x659e70, 0x66d930),
    { { { 57.0f, 14.0f, 14.0f, 14.0f, 14.0f, 14.0f, 60.0f }, { 57.0f, 16.0f, 16.0f, 16.0f, 15.0f, 14.0f, 60.0f }, { 57.0f, 16.0f, 16.0f, 16.0f, 15.0f, 14.0f, 60.0f } },
      { { 54.0f, 12.0f, 12.0f, 12.0f, 12.0f, 12.0f, 58.0f }, { 54.0f, 14.0f, 14.0f, 14.0f, 13.0f, 12.0f, 58.0f }, { 54.0f, 14.0f, 14.0f, 14.0f, 13.0f, 12.0f, 58.0f } },
      { { 20.0f, 15.0f, 19.0f, 21.0f, 9.0f, 0.0f, 25.0f }, { 20.0f, 17.0f, 21.0f, 20.0f, 10.0f, 0.0f, 25.0f }, { 25.0f, 18.0f, 22.0f, 22.0f, 10.0f, 0.0f, 30.0f } },
      { { 20.0f, 15.0f, 19.0f, 21.0f, 9.0f, 0.0f, 25.0f }, { 20.0f, 17.0f, 21.0f, 22.0f, 10.0f, 0.0f, 25.0f }, { 25.0f, 17.0f, 21.0f, 22.0f, 10.0f, 0.0f, 30.0f } } } },
  { { "Jungle", 0, NULL, BR_BY_REGION(0x210e50, 0x20eb80, 0x222640), BR_BY_REGION(0x211c10, 0x20f940, 0x223400) },
    BR_BY_REGION(0x65c140, 0x659e70, 0x66d930), BR_BY_REGION(0x7d0c90, 0x7ce9c0, 0x7e2480), BR_BY_REGION(0x7d0c90, 0x7ce9c0, 0x7e2480), BR_BY_REGION(0x7d0f70, 0x7ceca0, 0x7e2760), BR_BY_REGION(0x7d0f70, 0x7ceca0, 0x7e2760), BR_BY_REGION(0x7d1240, 0x7cef70, 0x7e2a30),
    { { { 57.0f, 19.0f, 19.0f, 19.0f, 19.0f, 19.0f, 60.0f }, { 57.0f, 21.0f, 19.0f, 19.0f, 19.0f, 19.0f, 60.0f }, { 57.0f, 23.0f, 21.0f, 21.0f, 21.0f, 21.0f, 60.0f } },
      { { 54.0f, 17.0f, 17.0f, 17.0f, 16.0f, 16.0f, 60.0f }, { 54.0f, 19.0f, 17.0f, 17.0f, 16.0f, 16.0f, 60.0f }, { 54.0f, 21.0f, 19.0f, 19.0f, 18.0f, 18.0f, 60.0f } },
      { { 25.0f, 22.0f, 22.0f, 22.0f, 20.0f, 17.0f, 30.0f }, { 27.0f, 24.0f, 23.0f, 22.0f, 20.0f, 17.0f, 30.0f }, { 27.0f, 26.0f, 25.0f, 24.0f, 22.0f, 20.0f, 30.0f } },
      { { 25.0f, 22.0f, 21.0f, 21.0f, 20.0f, 17.0f, 30.0f }, { 27.0f, 24.0f, 23.0f, 21.0f, 20.0f, 17.0f, 30.0f }, { 27.0f, 26.0f, 25.0f, 23.0f, 22.0f, 19.0f, 30.0f } } } },
  { { "Mirror Desert", 0x10, NULL, BR_BY_REGION(0x20ae20, 0x208b50, 0x21c610), BR_BY_REGION(0x20cd40, 0x20aa70, 0x21e530) },
    BR_BY_REGION(0x211c10, 0x20f940, 0x223400), BR_BY_REGION(0x2fff90, 0x2fdcc0, 0x311780), BR_BY_REGION(0x2fff90, 0x2fdcc0, 0x311780), BR_BY_REGION(0x300230, 0x2fdf60, 0x311a20), BR_BY_REGION(0x300230, 0x2fdf60, 0x311a20), BR_BY_REGION(0x300500, 0x2fe230, 0x311cf0),
    { { { 57.0f, 22.0f, 22.0f, 22.0f, 22.0f, 22.0f, 60.0f }, { 57.0f, 24.0f, 22.0f, 22.0f, 22.0f, 22.0f, 60.0f }, { 57.0f, 25.0f, 23.0f, 23.0f, 23.0f, 23.0f, 60.0f } },
      { { 57.0f, 22.0f, 21.0f, 22.0f, 21.0f, 16.0f, 60.0f }, { 57.0f, 24.0f, 21.0f, 22.0f, 21.0f, 16.0f, 60.0f }, { 57.0f, 25.0f, 22.0f, 23.0f, 22.0f, 17.0f, 60.0f } },
      { { 33.0f, 27.0f, 22.0f, 22.0f, 19.0f, 18.0f, 40.0f }, { 33.0f, 27.0f, 24.0f, 24.0f, 20.0f, 18.0f, 40.0f }, { 33.0f, 30.0f, 27.0f, 27.0f, 22.0f, 19.0f, 40.0f } },
      { { 33.0f, 27.0f, 22.0f, 21.0f, 19.0f, 18.0f, 40.0f }, { 33.0f, 27.0f, 24.0f, 21.0f, 19.0f, 18.0f, 40.0f }, { 33.0f, 30.0f, 27.0f, 24.0f, 22.0f, 21.0f, 40.0f } } } },
  { { "Mirror Mountain", 0x10, NULL, BR_BY_REGION(0x20cd40, 0x20aa70, 0x21e530), BR_BY_REGION(0x20e380, 0x20c0b0, 0x21fb70) },
    BR_BY_REGION(0x300500, 0x2fe230, 0x311cf0), BR_BY_REGION(0x3d2af0, 0x3d0820, 0x3e42e0), BR_BY_REGION(0x3d2af0, 0x3d0820, 0x3e42e0), BR_BY_REGION(0x3d2d80, 0x3d0ab0, 0x3e4570), BR_BY_REGION(0x3d2d80, 0x3d0ab0, 0x3e4570), BR_BY_REGION(0x3d3050, 0x3d0d80, 0x3e4840),
    { { { 87.0f, 24.0f, 19.0f, 19.0f, 19.0f, 14.0f, 90.0f }, { 87.0f, 26.0f, 21.0f, 21.0f, 21.0f, 14.0f, 90.0f }, { 87.0f, 31.0f, 26.0f, 26.0f, 26.0f, 20.0f, 90.0f } },
      { { 83.0f, 18.0f, 18.0f, 18.0f, 18.0f, 14.0f, 90.0f }, { 83.0f, 20.0f, 20.0f, 19.0f, 19.0f, 15.0f, 90.0f }, { 83.0f, 25.0f, 25.0f, 24.0f, 24.0f, 20.0f, 90.0f } },
      { { 45.0f, 29.0f, 27.0f, 20.0f, 19.0f, 12.0f, 50.0f }, { 45.0f, 30.0f, 28.0f, 21.0f, 20.0f, 11.0f, 50.0f }, { 55.0f, 34.0f, 32.0f, 25.0f, 26.0f, 15.0f, 60.0f } },
      { { 45.0f, 28.0f, 25.0f, 19.0f, 18.0f, 11.0f, 50.0f }, { 45.0f, 28.0f, 27.0f, 19.0f, 17.0f, 10.0f, 50.0f }, { 55.0f, 31.0f, 30.0f, 22.0f, 20.0f, 10.0f, 60.0f } } } },
  { { "Mirror Coastline", 0x10, NULL, BR_BY_REGION(0x20faa0, 0x20d7d0, 0x221290), BR_BY_REGION(0x210e50, 0x20eb80, 0x222640) },
    BR_BY_REGION(0x3d3050, 0x3d0d80, 0x3e4840), BR_BY_REGION(0x550c50, 0x54e980, 0x562440), BR_BY_REGION(0x550c50, 0x54e980, 0x562440), BR_BY_REGION(0x550eb0, 0x54ebe0, 0x5626a0), BR_BY_REGION(0x550eb0, 0x54ebe0, 0x5626a0), BR_BY_REGION(0x551180, 0x54eeb0, 0x562970),
    { { { 47.0f, 17.0f, 17.0f, 17.0f, 17.0f, 17.0f, 50.0f }, { 47.0f, 18.0f, 18.0f, 17.0f, 17.0f, 17.0f, 50.0f }, { 47.0f, 20.0f, 20.0f, 19.0f, 19.0f, 17.0f, 50.0f } },
      { { 45.0f, 14.0f, 13.0f, 13.0f, 13.0f, 13.0f, 50.0f }, { 45.0f, 15.0f, 14.0f, 13.0f, 13.0f, 13.0f, 50.0f }, { 45.0f, 17.0f, 16.0f, 15.0f, 15.0f, 15.0f, 50.0f } },
      { { 30.0f, 14.0f, 13.0f, 13.0f, 12.0f, 11.0f, 40.0f }, { 30.0f, 16.0f, 14.0f, 13.0f, 12.0f, 11.0f, 40.0f }, { 30.0f, 18.0f, 16.0f, 15.0f, 14.0f, 13.0f, 40.0f } },
      { { 30.0f, 13.0f, 13.0f, 12.0f, 12.0f, 11.0f, 40.0f }, { 30.0f, 14.0f, 14.0f, 12.0f, 12.0f, 11.0f, 40.0f }, { 30.0f, 16.0f, 16.0f, 14.0f, 14.0f, 14.0f, 40.0f } } } },
  { { "Mirror Strip Mine", 0x10, NULL, BR_BY_REGION(0x20e380, 0x20c0b0, 0x21fb70), BR_BY_REGION(0x20faa0, 0x20d7d0, 0x221290) },
    BR_BY_REGION(0x551180, 0x54eeb0, 0x562970), BR_BY_REGION(0x65bbe0, 0x659910, 0x66d3d0), BR_BY_REGION(0x65bbe0, 0x659910, 0x66d3d0), BR_BY_REGION(0x65be70, 0x659ba0, 0x66d660), BR_BY_REGION(0x65be70, 0x659ba0, 0x66d660), BR_BY_REGION(0x65c140, 0x659e70, 0x66d930),
    { { { 57.0f, 14.0f, 14.0f, 14.0f, 14.0f, 14.0f, 60.0f }, { 57.0f, 16.0f, 16.0f, 16.0f, 15.0f, 14.0f, 60.0f }, { 57.0f, 16.0f, 16.0f, 16.0f, 15.0f, 14.0f, 60.0f } },
      { { 54.0f, 12.0f, 12.0f, 12.0f, 12.0f, 12.0f, 58.0f }, { 54.0f, 14.0f, 14.0f, 14.0f, 13.0f, 12.0f, 58.0f }, { 54.0f, 14.0f, 14.0f, 14.0f, 13.0f, 12.0f, 58.0f } },
      { { 20.0f, 15.0f, 19.0f, 21.0f, 9.0f, 0.0f, 25.0f }, { 20.0f, 17.0f, 21.0f, 20.0f, 10.0f, 0.0f, 25.0f }, { 25.0f, 18.0f, 22.0f, 22.0f, 10.0f, 0.0f, 30.0f } },
      { { 20.0f, 15.0f, 19.0f, 21.0f, 9.0f, 0.0f, 25.0f }, { 20.0f, 17.0f, 21.0f, 22.0f, 10.0f, 0.0f, 25.0f }, { 25.0f, 17.0f, 21.0f, 22.0f, 10.0f, 0.0f, 30.0f } } } },
  { { "Mirror Jungle", 0x10, NULL, BR_BY_REGION(0x210e50, 0x20eb80, 0x222640), BR_BY_REGION(0x211c10, 0x20f940, 0x223400) },
    BR_BY_REGION(0x65c140, 0x659e70, 0x66d930), BR_BY_REGION(0x7d0c90, 0x7ce9c0, 0x7e2480), BR_BY_REGION(0x7d0c90, 0x7ce9c0, 0x7e2480), BR_BY_REGION(0x7d0f70, 0x7ceca0, 0x7e2760), BR_BY_REGION(0x7d0f70, 0x7ceca0, 0x7e2760), BR_BY_REGION(0x7d1240, 0x7cef70, 0x7e2a30),
    { { { 57.0f, 19.0f, 19.0f, 19.0f, 19.0f, 19.0f, 60.0f }, { 57.0f, 21.0f, 19.0f, 19.0f, 19.0f, 19.0f, 60.0f }, { 57.0f, 23.0f, 21.0f, 21.0f, 21.0f, 21.0f, 60.0f } },
      { { 54.0f, 17.0f, 17.0f, 17.0f, 16.0f, 16.0f, 60.0f }, { 54.0f, 19.0f, 17.0f, 17.0f, 16.0f, 16.0f, 60.0f }, { 54.0f, 21.0f, 19.0f, 19.0f, 18.0f, 18.0f, 60.0f } },
      { { 25.0f, 22.0f, 22.0f, 22.0f, 20.0f, 17.0f, 30.0f }, { 27.0f, 24.0f, 23.0f, 22.0f, 20.0f, 17.0f, 30.0f }, { 27.0f, 26.0f, 25.0f, 24.0f, 22.0f, 20.0f, 30.0f } },
      { { 25.0f, 22.0f, 21.0f, 21.0f, 20.0f, 17.0f, 30.0f }, { 27.0f, 24.0f, 23.0f, 21.0f, 20.0f, 17.0f, 30.0f }, { 27.0f, 26.0f, 25.0f, 23.0f, 22.0f, 19.0f, 30.0f } } } },
  { { "Load and Gamewin", 2, NULL, BR_BY_REGION(0x1f6b70, 0x1f48a0, 0x208360), BR_BY_REGION(0x1f7680, 0x1f53b0, 0x208e70) },
    BR_BY_REGION(0x7d1240, 0x7cef70, 0x7e2a30), BR_BY_REGION(0x7e3aa0, 0x7e17d0, 0x7f5290), BR_BY_REGION(0x2fff90, 0x2fdcc0, 0x311780), BR_BY_REGION(0x300230, 0x2fdf60, 0x311a20), BR_BY_REGION(0x300230, 0x2fdf60, 0x311a20), BR_BY_REGION(0x300500, 0x2fe230, 0x311cf0),
    { { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } } } },
  { { "Reset To First Round", 2, NULL, BR_BY_REGION(0x1f8190, 0x1f5ec0, 0x209980), BR_BY_REGION(0x1f8620, 0x1f6350, 0x209e10) },
    0, 0, 0, 0, 0, 0,
    { { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } } } },
  { { "Reset To First Season", 2, NULL, BR_BY_REGION(0x1f8620, 0x1f6350, 0x209e10), BR_BY_REGION(0x1f8ab0, 0x1f67e0, 0x20a2a0) },
    0, 0, 0, 0, 0, 0,
    { { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } } } },
  { { "Reset To First Year", 2, NULL, BR_BY_REGION(0x1f8ab0, 0x1f67e0, 0x20a2a0), BR_BY_REGION(0x1f8f40, 0x1f6c70, 0x20a730) },
    0, 0, 0, 0, 0, 0,
    { { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } },
      { { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f }, { 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 30.0f, 120.0f } } } },
};
MenuItem *BrMenuTracks[16] = {
  &BrTracks[0].item, &BrTracks[1].item, &BrTracks[2].item, &BrTracks[3].item, &BrTracks[4].item, &BrTracks[5].item, &BrTracks[6].item, &BrTracks[7].item, &BrTracks[8].item, &BrTracks[9].item, &BrTracks[10].item, &BrTracks[11].item, &BrTracks[12].item, &BrTracks[13].item, NULL, NULL
};


/* ---- the front end's pictures (the paint shop, the Controller Pak screens) */

BrImage BrImg_CB40 = { NULL, BR_BY_REGION(0x1c07c0, 0x1bf900, 0x1d7140), BR_BY_REGION(0x1c4560, 0x1c36a0, 0x1daee0), 4, 320, 0xf0, 0x18, 0, 0, 640, 480, 0 };
BrImage BrImg_CB70 = { NULL, BR_BY_REGION(0x1c4560, 0x1c36a0, 0xf8b60), BR_BY_REGION(0x1c5b00, 0x1c4c40, 0xf9e50), 0x10, BR_BY_REGION(284, 284, 280), BR_BY_REGION(0x28, 0x28, 0x22), BR_BY_REGION(5, 5, 2), BR_BY_REGION(42, 42, 46), BR_BY_REGION(14, 14, 22), BR_BY_REGION(568, 568, 560), BR_BY_REGION(80, 80, 68), 0 };
BrImage BrImg_CBA0 = { NULL, BR_BY_REGION(0x1c5b00, 0x1c4c40, 0x1daee0), BR_BY_REGION(0x1c5f50, 0x1c5090, 0x1db330), 8, 48, 0x46, 0x46, 0, 0, 48, 70, 0 };
BrImage BrImg_CBD0 = { NULL, BR_BY_REGION(0x1c65d0, 0x1c5710, 0x1db9b0), BR_BY_REGION(0x1c66a0, 0x1c57e0, 0x1dba80), 8, 32, 0x2e, 0x2e, 186, 162, 32, 46, 0 };
BrImage BrImg_CC00 = { NULL, BR_BY_REGION(0x1c65d0, 0x1c5710, 0x1db9b0), BR_BY_REGION(0x1c66a0, 0x1c57e0, 0x1dba80), 8, 32, 0x2e, 0x2e, 94, 162, -32, 46, 0 };
BrImage BrImg_CC30 = { NULL, BR_BY_REGION(0x1c6420, 0x1c5560, 0x1db800), BR_BY_REGION(0x1c65d0, 0x1c5710, 0x1db9b0), 8, 32, 0x2a, 0x2a, 186, 208, 32, 42, 0 };
BrImage BrImg_CC60 = { NULL, BR_BY_REGION(0x1c6420, 0x1c5560, 0x1db800), BR_BY_REGION(0x1c65d0, 0x1c5710, 0x1db9b0), 8, 32, 0x2a, 0x2a, 94, 208, -32, 42, 0 };
BrImage BrImg_CC90 = { NULL, BR_BY_REGION(0x1c5f50, 0x1c5090, 0x1db330), BR_BY_REGION(0x1c60c0, 0x1c5200, 0x1db4a0), 8, 48, 0x2a, 0x2a, 132, 208, 48, 42, 0 };
BrImage BrImg_CCC0 = { NULL, BR_BY_REGION(0x1c60c0, 0x1c5200, 0x1db4a0), BR_BY_REGION(0x1c6420, 0x1c5560, 0x1db800), 8, 48, 0x5c, 0x2e, 132, 120, 48, 92, 0 };
BrImage BrImg_CCF0 = { NULL, BR_BY_REGION(0x1c66a0, 0x1c57e0, 0x1dba80), BR_BY_REGION(0x1c6850, 0x1c5990, 0x1dbc30), 8, 32, 0x30, 0x30, 184, 116, 32, 48, 0 };
BrImage BrImg_CD20 = { NULL, BR_BY_REGION(0x1c66a0, 0x1c57e0, 0x1dba80), BR_BY_REGION(0x1c6850, 0x1c5990, 0x1dbc30), 8, 32, 0x30, 0x30, 96, 116, -32, 48, 0 };
BrImage BrImg_CD50 = { NULL, BR_BY_REGION(0x1c6850, 0x1c5990, 0x1dbc30), BR_BY_REGION(0x1c6980, 0x1c5ac0, 0x1dbd60), 8, 48, 0x18, 0x18, 132, 248, 48, 24, 0 };
BrImage BrImg_CD80 = { NULL, BR_BY_REGION(0x1c6980, 0x1c5ac0, 0x1dbd60), BR_BY_REGION(0x1c6ac0, 0x1c5c00, 0x1dbea0), 8, 48, 0x18, 0x18, 132, 96, 48, 24, 0 };
BrImage BrImg_CDB0 = { NULL, BR_BY_REGION(0x1c6ac0, 0x1c5c00, 0x1dbea0), BR_BY_REGION(0x1c6b20, 0x1c5c60, 0x1dbf00), 4, 48, 0xa, 0xa, 0, 0, 48, 10, 0 };
BrImage BrImg_CDE0 = { NULL, BR_BY_REGION(0x1c6b20, 0x1c5c60, 0x1dbf00), BR_BY_REGION(0x1c6bc0, 0x1c5d00, 0x1dbfa0), 4, 48, 0xe, 0xe, 0, 0, 48, 14, 0 };
BrImage BrImg_CE10 = { NULL, BR_BY_REGION(0x1c6bc0, 0x1c5d00, 0x1dbfa0), BR_BY_REGION(0x1c6c30, 0x1c5d70, 0x1dc010), 4, 32, 0x56, 0x56, 0, 0, 32, 86, 0 };
BrImage BrImg_CE40 = { NULL, BR_BY_REGION(0x1c6c30, 0x1c5d70, 0x1dc010), BR_BY_REGION(0x1c6c70, 0x1c5db0, 0x1dc050), 4, 32, 0x56, 0x56, 0, 0, 32, 86, 0 };
BrImage BrImg_CE70 = { NULL, BR_BY_REGION(0x1c6c70, 0x1c5db0, 0x1dc070), BR_BY_REGION(0x1c6d70, 0x1c5eb0, 0x1dc0f0), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_CEA0 = { NULL, BR_BY_REGION(0x1c6d70, 0x1c5eb0, 0x1dc0f0), BR_BY_REGION(0x1c6e40, 0x1c5f80, 0x1dc130), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_CED0 = { NULL, BR_BY_REGION(0x1c6e40, 0x1c5f80, 0x1dc130), BR_BY_REGION(0x1c6ef0, 0x1c6030, 0x1dc1b0), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_CF00 = { NULL, BR_BY_REGION(0x1c6ef0, 0x1c6030, 0x1dc1b0), BR_BY_REGION(0x1c6fd0, 0x1c6110, 0x1dc210), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_CF30 = { NULL, BR_BY_REGION(0x1c6fd0, 0x1c6110, 0x1dc210), BR_BY_REGION(0x1c70c0, 0x1c6200, 0x1dc250), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_CF60 = { NULL, BR_BY_REGION(0x1c70c0, 0x1c6200, 0x1dc250), BR_BY_REGION(0x1c71b0, 0x1c62f0, 0x1dc2b0), 4, 48, 0xc, 0xc, 0, 0, 0, 0, 0 };
BrImage BrImg_CF90 = { NULL, BR_BY_REGION(0x1c71b0, 0x1c62f0, 0x1dc2b0), BR_BY_REGION(0x1c72d0, 0x1c6410, 0x1dc340), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_CFC0 = { NULL, BR_BY_REGION(0x1c72d0, 0x1c6410, 0x1dc340), BR_BY_REGION(0x1c73d0, 0x1c6510, 0x1dc3c0), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_CFF0 = { NULL, BR_BY_REGION(0x1c73d0, 0x1c6510, 0x1dc3c0), BR_BY_REGION(0x1c74c0, 0x1c6600, 0x1dc460), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D020 = { NULL, BR_BY_REGION(0x1c74c0, 0x1c6600, 0x1dc460), BR_BY_REGION(0x1c75b0, 0x1c66f0, 0x1dc4f0), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D050 = { NULL, BR_BY_REGION(0x1c75b0, 0x1c66f0, 0x1dc4f0), BR_BY_REGION(0x1c76b0, 0x1c67f0, 0x1dc540), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D080 = { NULL, BR_BY_REGION(0x1c76b0, 0x1c67f0, 0x1dc540), BR_BY_REGION(0x1c77a0, 0x1c68e0, 0x1dc5a0), 4, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D0B0 = { NULL, BR_BY_REGION(0x1c77a0, 0x1c68e0, 0x1dc5a0), BR_BY_REGION(0x1c79b0, 0x1c6af0, 0x1dc7b0), 0x10, 24, 0x18, 0x18, 108, 220, 24, 24, 0 };
BrImage BrImg_D0E0 = { NULL, BR_BY_REGION(0x1c79b0, 0x1c6af0, 0x1dc7b0), BR_BY_REGION(0x1c7ba0, 0x1c6ce0, 0x1dc9a0), 0x10, 24, 0x18, 0x18, 174, 220, 24, 24, 0 };
BrImage BrImg_D110 = { NULL, BR_BY_REGION(0x1c7dc0, 0x1c6f00, 0x1dcbc0), BR_BY_REGION(0x1c7e90, 0x1c6fd0, 0x1dcc90), 8, 24, 0x1a, 0x1a, 244, 272, 24, 26, 0 };
BrImage BrImg_D140 = { NULL, BR_BY_REGION(0x1c7e90, 0x1c6fd0, 0x1dcc90), BR_BY_REGION(0x1c7f20, 0x1c7060, 0x1dcd20), 8, 24, 0x18, 0x18, 150, 120, 24, 24, 0 };
BrImage BrImg_D170 = { NULL, BR_BY_REGION(0x1c7f20, 0x1c7060, 0x1dcd20), BR_BY_REGION(0x1c7f80, 0x1c70c0, 0x1dcd80), 8, 24, 0x1a, 0x1a, 150, 120, 24, 26, 0 };
BrImage BrImg_D1A0 = { NULL, BR_BY_REGION(0x1c7f80, 0x1c70c0, 0x1dcd80), BR_BY_REGION(0x1c7fc0, 0x1c7100, 0x1dcdc0), 8, 16, 0x10, 0x10, 150, 120, 16, 16, 0 };
BrImage BrImg_D1D0 = { NULL, BR_BY_REGION(0x1c7fc0, 0x1c7100, 0x1dcdc0), BR_BY_REGION(0x1c8000, 0x1c7140, 0x1dce00), 8, 24, 0x18, 0x18, 150, 120, 24, 24, 0 };
BrImage BrImg_D200 = { NULL, BR_BY_REGION(0x1c8000, 0x1c7140, 0x1dce00), BR_BY_REGION(0x1c8070, 0x1c71b0, 0x1dce70), 8, 24, 0x1a, 0x1a, 150, 120, 24, 26, 0 };
BrImage BrImg_D230 = { NULL, BR_BY_REGION(0x1c8070, 0x1c71b0, 0x1dce70), BR_BY_REGION(0x1cab10, 0x1c9c50, 0x1df910), 8, 512, 0xd4, 4, 66, 118, 512, 212, 0 };
BrImage BrImg_D260 = { NULL, BR_BY_REGION(0x1cab10, 0x1c9c50, 0x1df910), BR_BY_REGION(0x1cab30, 0x1c9c70, 0x1df930), 4, 16, 2, 2, 0, 0, 0, 0, 0 };
BrImage BrImg_D290 = { NULL, BR_BY_REGION(0x1cab30, 0x1c9c70, 0x1df930), BR_BY_REGION(0x1cab50, 0x1c9c90, 0x1df950), 4, 16, 2, 2, 74, 114, 46, 36, 0 };
BrImage BrImg_D2C0 = { NULL, BR_BY_REGION(0x1cab50, 0x1c9c90, 0x1df950), BR_BY_REGION(0x1caea0, 0x1c9fe0, 0x1dfca0), 4, 800, 0x10, 8, 0, 0, 800, 16, 0 };
BrImage BrImg_D2F0 = { NULL, BR_BY_REGION(0x1caea0, 0x1c9fe0, 0x1dfca0), BR_BY_REGION(0x1caed0, 0x1ca010, 0x1dfcd0), 0, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D320 = { NULL, BR_BY_REGION(0x1caed0, 0x1ca010, 0x1dfcd0), BR_BY_REGION(0x1caf00, 0x1ca040, 0x1dfd00), 0, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D350 = { NULL, BR_BY_REGION(0x1caf00, 0x1ca040, 0x1dfd00), BR_BY_REGION(0x1caf70, 0x1ca0b0, 0x1dfd70), 0, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D380 = { NULL, BR_BY_REGION(0x1caf70, 0x1ca0b0, 0x1dfd70), BR_BY_REGION(0x1cb010, 0x1ca150, 0x1dfe10), 0, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D3B0 = { NULL, BR_BY_REGION(0x1cb010, 0x1ca150, 0x1dfe10), BR_BY_REGION(0x1cb0f0, 0x1ca230, 0x1dfef0), 0, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D3E0 = { NULL, BR_BY_REGION(0x1cb0f0, 0x1ca230, 0x1dfef0), BR_BY_REGION(0x1cb230, 0x1ca370, 0x1e0030), 0, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D410 = { NULL, BR_BY_REGION(0x1cb230, 0x1ca370, 0x1e0030), BR_BY_REGION(0x1cb300, 0x1ca440, 0x1e0100), 0, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_D440 = { NULL, BR_BY_REGION(0x1cb300, 0x1ca440, 0x1e0100), BR_BY_REGION(0x1cb410, 0x1ca550, 0x1e0210), 0, 0, 0, 0, 0, 0, 0, 0, 0 };
BrImage BrImg_DD20 = { NULL, BR_BY_REGION(0x1c7ba0, 0x1c6ce0, 0x1dc9a0), BR_BY_REGION(0x1c7dc0, 0x1c6f00, 0x1dcbc0), 0x10, 24, 0x18, 0x18, 0, 0, 24, 24, 0 };

/* each decal slot's preview picture */
BrImage *BrImgsDecal[10] = { &BrImg_CBD0, &BrImg_CC00, &BrImg_CC30, &BrImg_CC60, &BrImg_CC90, &BrImg_CCC0, &BrImg_CCF0, &BrImg_CD20, &BrImg_CD50, &BrImg_CD80 };

/* the paint shop's tool pictures, the brush sizes first */
BrImage *BrImgsTool[13] = { &BrImg_CE10, &BrImg_CE70, &BrImg_CED0, &BrImg_CEA0, &BrImg_CF00, &BrImg_CF30, &BrImg_CF60, &BrImg_CF90, &BrImg_CFC0, &BrImg_CFF0, &BrImg_D020, &BrImg_D050, &BrImg_D080 };

/* the four rectangle style pictures */
BrImage *BrImgsStyleRect[4] = { &BrImg_D2F0, &BrImg_D320, &BrImg_D350, &BrImg_D380 };

/* the four oval style pictures */
BrImage *BrImgsStyleOval[4] = { &BrImg_D3B0, &BrImg_D3E0, &BrImg_D410, &BrImg_D440 };

/* ---- the front end's ROM pictures: ROM range, where loaded, size and format */

BrRomImage BrRomImgBackground = { { BR_BY_REGION(0x1c07c0, 0x1bf900, 0x1d7140), BR_BY_REGION(0x1c4560, 0x1c36a0, 0x1daee0), NULL }, 0x140, 0xf0, 4, 0 };   /* the menu background */
BrRomImage BrRomImgPanel = { { BR_BY_REGION(0xdc0d0, 0xdf0b0, 0xf8b60), BR_BY_REGION(0xdd030, 0xe0010, 0xf9e50), NULL }, 0x118, BR_BY_REGION(0x2a, 0x2a, 0x22), 3, 2 };   /* the title bar */
BrRomImage BrRomImgMainPanel = { { BR_BY_REGION(0xdade0, 0xdddc0, 0xf8b60), BR_BY_REGION(0xdc0d0, 0xdf0b0, 0xf9e50), NULL }, 0x118, 0x22, 3, 2 };   /* the main menu's panel */
BrRomImage BrRomImgBtnA = { { BR_BY_REGION(0x1c77a0, 0x1c68e0, 0x1dc5a0), BR_BY_REGION(0x1c79b0, 0x1c6af0, 0x1dc7b0), NULL }, 0x18, 0x18, 0, 2 };   /* the A button */
BrRomImage BrRomImgBtnB = { { BR_BY_REGION(0x1c79b0, 0x1c6af0, 0x1dc7b0), BR_BY_REGION(0x1c7ba0, 0x1c6ce0, 0x1dc9a0), NULL }, 0x18, 0x18, 0, 2 };   /* the B button */
BrRomImage BrRomImgLayoutA = { { BR_BY_REGION(0x201a00, 0x1ff730, 0x2131f0), BR_BY_REGION(0x201d20, 0x1ffa50, 0x213510), NULL }, 0xd0, 0x60, 4, 0 };   /* the controller diagram, type A */
BrRomImage BrRomImgLayoutB = { { BR_BY_REGION(0x201d20, 0x1ffa50, 0x213510), BR_BY_REGION(0x202090, 0x1ffdc0, 0x213880), NULL }, 0xd0, 0x60, 4, 0 };   /* type B */
BrRomImage BrRomImgLayoutC = { { BR_BY_REGION(0x202090, 0x1ffdc0, 0x213880), BR_BY_REGION(0x202370, 0x2000a0, 0x213b60), NULL }, 0xd0, 0x60, 4, 0 };   /* type C */
BrRomImage BrRomImgLayoutD = { { BR_BY_REGION(0x202370, 0x2000a0, 0x213b60), BR_BY_REGION(0x202680, 0x2003b0, 0x213e70), NULL }, 0xd0, 0x60, 4, 0 };   /* type D */
BrRomImage BrRomImgWheel = { { BR_BY_REGION(0x202680, 0x2003b0, 0x213e70), BR_BY_REGION(0x202950, 0x200680, 0x214140), NULL }, 0xd0, 0x60, 4, 0 };   /* the steering wheel */
#if TGR_REGION_JPN
BrRomImage BrRomImgJpnTitle = { { 0x1f29d0, 0x1f5ea0, NULL }, 400, 300, 2, 1 };   /* the Japanese title picture */
#endif

/* the six seasons: the name on the season screens, and the one on the car
 * select (the cartridge's round table holds these as addresses in its first
 * two words) */
const char *const BrRoundNames[6][2] = {
  { "First Season", "Spring" },
  { "Second Season", "Summer" },
  { "Third Season", "Fall" },
  { "Fourth Season", "Winter" },
  { "Fifth Season", "Professional" },
  { "Sixth Season", "Expert" },
};

/* the car-select screen's name for each car (the cartridge's car records
 * hold these as addresses) */
const char *const BrCarNames[13] = {
  "TYPE-CE", "TYPE-ES", "TYPE-NS",
#if TGR_REGION_JPN
  "TYPE-PJ",
#else
  "TYPE-RS",
#endif
  "TYPE-SP", "TYPE-PS",
#if TGR_REGION_JPN
  "TYPE-TR",
#else
  "TYPE-M3",
#endif
  "TYPE-IP", "TYPE-LD",
#if TGR_REGION_JPN
  "TYPE-MN",
#else
  "Helmet",
#endif
  "Milk Truck", "CUPRA", "Beach Ball",
};

/* the race's rev counter: each view's dial face and its rev-lamp frame, 64 by 64 texels of 8 bits,
 * each in a buffer of its own */
static unsigned char s_dialBuf[4][0x1000];
BrRomImage BrHudDial[2] = {
  { { 0, 0, s_dialBuf[0] }, 64, 64, 2, 1 },
  { { 0, 0, s_dialBuf[1] }, 64, 64, 2, 1 },
};
BrRomImage BrHudLamp[2] = {
  { { 0, 0, s_dialBuf[2] }, 64, 64, 2, 1 },
  { { 0, 0, s_dialBuf[3] }, 64, 64, 2, 1 },
};
