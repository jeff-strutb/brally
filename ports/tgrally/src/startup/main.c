/* main.c -- the main game thread
 */
#include "tgr/common.h"
#include "tgr/gbi.h"
#include "tgr/core.h"
#include "tgr/load.h"
#include "tgr/model.h"
#include "tgr/track.h"
#include "tgr/textures.h"
#include "../../platform/os/pack.h"

/* -- declarations -- */
void BrSchedInit(void);
void BrStub8021C740(void);
void BrStub8021C6B0(void);
void BrEntAllReset(void);
void BrBootCheck(void);
void BrFadeSet(float level);
void BrIntroScreen(void);
void BrIfaceMemReset(void);
void BrPaintShopMemInit(void);
#if TGR_REGION_EUR || TGR_REGION_JPN
int BrOptionsEepromLoad(void);
#endif
int BrCpakCheck(int, unsigned char);
void BrVolumesApply(void);
void BrMusicInit(const void *);
void BrMainLoop(void);
extern int D_80270784;
extern char D_80307F00[0xDE5C];         /* the saved time-attack ghost: the room for the biggest the game unpacks */
#define BR_ROM_MODULES TGR_AT(000EBC00)         /* the front end's music module */
void BrMusicStop(void);
void BrMusicStart(const void *);
void BrModPack(unsigned int rom);
unsigned char *BrFrontFile(unsigned int rom, int *size);
extern unsigned int D_8026FF24[];       /* each track's music: its ROM offset */
extern int D_8028B940;                  /* the track */
extern int D_8026FF58;                  /* animate the scene: 0 no, -1 frozen, else run */
extern BrModel *D_8026FF54;             /* the scene model and its animations */
extern float D_8028AAD8;                /* seconds this frame */
void BrAnimUpdate(BrAnimSet *set);
void BrModelDraw(BrModel *model, float m[4][4]);
void BrVec3Cross(float *out, float *a, float *b);
void BrVec3Direction(float *out, float *from, float *to);
void BrVec3MulAdd(float *out, float *a, float *b, float k);
void guScaleF(float m[4][4], float x, float y, float z);
void guMtxCatF(float a[4][4], float b[4][4], float out[4][4]);
extern int D_8026FF5C;                  /* the start sequence is running */
extern float D_8026FF60;                /* how far the scene model has risen */
extern Gfx *D_8028A858;
extern void *D_8028A878;
extern float D_8031AB10[4][4];
extern GfxData D_8028C368[];            /* the display lists in the game's initialised data: */
extern GfxData D_8028C4F0[];            /* the menus' 3-D setups, */
extern GfxData D_8028C5D8[];
extern GfxData D_80271DB0[];            /* the menu ring and backdrop, */
extern GfxData D_80271F28[];
extern char D_8028A900[];               /* and the clip-ratio lists (0x28 bytes each, */
extern GfxData D_8028A9C8[];            /* the last the car setup's) */
/* -- end declarations -- */

/* The display lists the game's initialised data holds, as the builder read them into native
 * commands and vertices (tgr_conv_startup): the menus' setups, ring and backdrop, and the
 * clip ratios, and the lists they call.  The backdrop's and ring's vertices are arrays the
 * game fills itself (D_80351A20, D_80315FF0); the lists name them as they are.  The pack holds
 * each list's address and its commands. */
typedef struct StartupList {
  const GfxData *src;
  Gfx *cmd;
  int n;
} StartupList;
typedef struct StartupRoot {
  int n;
  int pad[3];
  StartupList list[1];
} StartupRoot;
#define STARTUP_LISTS 64

/* the lists a list calls or jumps to, added to the table when they are not in it yet */
static int StartupListAdd(const GfxData **seen, int n, const GfxData *d)
{
  int i;

  for (i = 0; i < n; i++) {
    if (seen[i] == d) {
      return n;
    }
  }
  seen[n] = d;
  return n + 1;
}

/* BUILDER: read the lists (gx_mesh_*) and keep them in the pack. */
static void BrStartupListsPack(void)
{
  const GfxData *seen[STARTUP_LISTS];
  StartupRoot *root;
  int n;
  int i;
  int k;

  n = 0;
  tgr_pack_begin(TGR_PK(TGR_PK_STARTUP, 0));
  gx_mesh_begin(0, 0);
  gx_mesh_live(D_8028C368);
  gx_mesh_list(D_8028C4F0);
  gx_mesh_list(D_8028C5D8);
  gx_mesh_live(D_80271DB0);
  gx_mesh_list(D_80271F28);
  for (i = 0; i < 5; i++) {
    gx_mesh_list((const GfxData *)(D_8028A900 + i * 0x28));
  }
  gx_mesh_list(D_8028A9C8);
  gx_mesh_end();
  n = StartupListAdd(seen, n, D_8028C368);
  n = StartupListAdd(seen, n, D_8028C4F0);
  n = StartupListAdd(seen, n, D_8028C5D8);
  n = StartupListAdd(seen, n, D_80271DB0);
  n = StartupListAdd(seen, n, D_80271F28);
  for (i = 0; i < 5; i++) {
    n = StartupListAdd(seen, n, (const GfxData *)(D_8028A900 + i * 0x28));
  }
  n = StartupListAdd(seen, n, D_8028A9C8);
  for (i = 0; i < n; i++) {
    const Gfx *c = gx_data_list(seen[i]);
    int len = gx_data_list_len(seen[i]);

    for (k = 0; k < len; k++) {
      if ((c[k].op == GX_CALL_DATA || c[k].op == GX_JUMP_DATA) && c[k].p != 0 && n < STARTUP_LISTS) {
        n = StartupListAdd(seen, n, (const GfxData *)c[k].p);
      }
    }
  }
  root = (StartupRoot *)tgr_pack_alloc(sizeof *root + (n - 1) * sizeof(StartupList));
  root->n = n;
  for (i = 0; i < n; i++) {
    root->list[i].src = seen[i];
    root->list[i].cmd = gx_data_list(seen[i]);
    root->list[i].n = gx_data_list_len(seen[i]);
  }
  tgr_pack_end(root);
}

/* The builder (tgr --convert, after the initialised data is lifted): everything the game
 * would convert once at start-up -- the display lists in its initialised data, the textures
 * and palettes it binds itself (startup/textures.c), and the music modules (the menus' tune
 * and every track's). */
void tgr_conv_startup(void)
{
  int i;
  int k;

  BrStartupListsPack();
  tgr_conv_textures();
  BrModPack(BR_ROM_MODULES);
  for (i = 0; i < 10; i++) {            /* (a track's music: the table's last two are not modules) */
    for (k = 0; k < i && D_8026FF24[k] != D_8026FF24[i]; k++) {
    }
    if (k == i && D_8026FF24[i] != BR_ROM_MODULES) {
      BrModPack(D_8026FF24[i]);
    }
  }
}

/* The converted lists put where the game finds the lists it loaded. */
static void BrStartupInstall(void)
{
  const StartupRoot *root;
  int i;

  root = (const StartupRoot *)tgr_pack_root(TGR_PK(TGR_PK_STARTUP, 0));
  for (i = 0; i < root->n; i++) {
    gx_data_list_set(root->list[i].src, root->list[i].cmd, root->list[i].n);
  }
}

/* WHAT IT DOES: The main game thread: bring up the scheduler, reset the
 * cars, set the first game mode (the title), unpack the front end's data,
 * wait until the controller-pak checks pass, apply the volumes, start the
 * music (its modules converted by the builder), report the big record sizes on the debug output
 * and run the main loop for good.  Europe skips the controller-pak checks
 * when the options load from the cartridge's EEPROM, and reports one more
 * record size. */
/* @implements 0x802001B4 tgr BrMainThread */
void BrMainThread(void *arg)
{
  BrStartupInstall();
  BrSchedInit();
  BrStub8021C740();
  BrStub8021C6B0();
  BrEntAllReset();
  BrBootCheck();
  BrFadeSet(0.0f);
  BrModeSet(BrIntroScreen);
  {
    int demoSize;
    const unsigned char *demo = BrFrontFile(BR_ROM_DEMOS, &demoSize);

    /* the saved time-attack ghost starts as the first demo (its length, D_80270784, marks it as none) */
    memcpy(D_80307F00, demo, demoSize < (int)sizeof D_80307F00 ? (size_t)demoSize : sizeof D_80307F00);
  }
  D_80270784 = 8;
  BrIfaceMemReset();
  BrPaintShopMemInit();
#if TGR_REGION_EUR || TGR_REGION_JPN
  if (!BrOptionsEepromLoad()) {
    BrIfaceMemReset();
    BrPaintShopMemInit();
    while (!BrCpakCheck(0, 1)) {
    }
    BrIfaceMemReset();
    BrPaintShopMemInit();
    while (!BrCpakCheck(2, 1)) {
    }
  }
#else
  while (!BrCpakCheck(0, 1)) {
  }
  BrIfaceMemReset();
  BrPaintShopMemInit();
  while (!BrCpakCheck(2, 1)) {
  }
#endif
  BrVolumesApply();
  BrMusicInit(tgr_pack_root(TGR_PK(TGR_PK_STARTUP, BR_ROM_MODULES)));
#if !TGR_REGION_JPN
#if TGR_REGION_EUR
  tgr_print("sizeof(OBJECT)=%d\n", 0x208);
#endif
  tgr_print("sizeof(UltraCarHeader)=%d\n", 0xdf88);
  tgr_print("sizeof(Vehicle)=%d\n", 0x2090);
  tgr_print("sizeof(Enemy)=%d\n", 0x78);
#endif
  BrMainLoop();
}

/* WHAT IT DOES: Switch to the current track's music: stop the player,
 * unpack the track's module into the music buffer and start it. */
/* @implements 0x80200320 tgr BrMusicLoadTrack */
void BrMusicLoadTrack(void)
{
  BrMusicStop();
  BrMusicStart(tgr_pack_root(TGR_PK(TGR_PK_STARTUP, D_8026FF24[D_8028B940])));
}

/* WHAT IT DOES: Step the scene's animations, if it has any; when they are
 * frozen, step them by zero time (so they are posed but do not move). */
/* @implements 0x8020037C tgr BrSceneAnimate */
void BrSceneAnimate(void)
{
  float dt;

  if (D_8026FF58 != 0) {
    if (D_8026FF58 == -1) {
      dt = D_8028AAD8;
      D_8028AAD8 = 0.0f;
    }
    BrAnimUpdate(D_8026FF54);
    if (D_8026FF58 == -1) {
      D_8028AAD8 = dt;
    }
  }
}

/* WHAT IT DOES: Draw the race-start scene model (the one BrSceneAnimate
 * steps) while the start sequence runs: it stands 2 units, plus the rise the
 * race tick gives it once the race is under way, above the point at 0x4C of
 * the object at 0x80025C70, turned to face along the line to that object's
 * point at 0x58 and moved back 0.3 across and 0.6 along it; the model matrix
 * is scaled down 1024 times and the model drawn through 0x80209D70. */
/* @implements 0x8020046C tgr BrSceneModelDraw */
void BrSceneModelDraw(void)
{
  float m[4][4];
  float pos[3];
  float right[3];
  BrPathSeg *seg;

  if (D_8026FF5C != 0) {
    if (tgr_track.path != 0) {
      seg = tgr_track.path;
      br_vec3_from(pos, &seg->pt[0].pos);          /* the segment at 0x4C and 0x58 */
      br_vec3_from(right, &seg->pt[0].right);
      m[0][3] = 0.0f;
      m[1][3] = 0.0f;
      m[2][3] = 0.0f;
      m[2][0] = 0.0f;
      m[2][1] = 0.0f;
      m[3][3] = 1.0f;
      m[2][2] = 1.0f;
      BrVec3Direction(m[1], pos, right);
      BrVec3Cross(m[0], m[1], m[2]);
      BrVec3Cross(m[1], m[2], m[0]);
      m[3][0] = pos[0];
      m[3][1] = pos[1];
      m[3][2] = pos[2] + 2.0f + D_8026FF60;
      BrVec3MulAdd(m[3], m[3], m[0], -0.3f);
      BrVec3MulAdd(m[3], m[3], m[1], -0.6f);
      gSPMatrix(D_8028A858++, &tgr_identity_mtx, 6);
      gSPMatrix(D_8028A858++, D_8028A878, 3);
      guScaleF(D_8031AB10, 1.0f / 1024, 1.0f / 1024, 1.0f / 1024);
      guMtxCatF(D_8031AB10, m, m);
      BrModelDraw(D_8026FF54, m);
    }
  }
}
