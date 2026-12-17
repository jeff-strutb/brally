/* frontconv.c -- the front end's files from the cartridge, converted once by the builder
 * (tgr --convert): the sound banks the menus load and the demos' recordings.  Each file is
 * unpacked into the pack as one TGR_PK(TGR_PK_FRONT, its ROM offset); the game takes it from
 * there (BrFrontFile) and reads no cartridge byte.  (The pictures, the rev counters' art and
 * the Japanese glyphs are native images: startup/textures.c.)
 */
#include <stdlib.h>
#include "tgr/common.h"
#include "tgr/load.h"
#include "../../platform/os/pack.h"

/* -- declarations -- */
#define BR_ROM_DEMO_A TGR_AT(000AD400)          /* the three demos' recordings */
#define BR_ROM_DEMO_B TGR_AT(000AD740)
#define BR_ROM_DEMO_C TGR_AT(000ADB00)
#define BR_ROM_BANK_A TGR_AT(001BF480)          /* the menus' move and choose sounds */
#define BR_ROM_BANK_B TGR_AT(001BFEC0)
#define BR_ROM_LOGO_A TGR_AT(001B5440)          /* the title's whoosh and hit */
#define BR_ROM_LOGO_B TGR_AT(001B93C0)
#if TGR_REGION_EUR || TGR_REGION_JPN
size_t BrDemoVarsConvert(unsigned char *ghost, int len, unsigned char *blob);
#endif
/* -- end declarations -- */

/* a file as the pack holds it: its length, then its bytes, then 0x100 zeros (a sound's
 * overrun) */
typedef struct FrontHead {
  unsigned int size;
  unsigned int pad[3];
} FrontHead;

/* ---- the game: what the builder made */

/* A file's bytes, and how many. */
unsigned char *BrFrontFile(unsigned int rom, int *size)
{
  FrontHead *h;

  h = (FrontHead *)tgr_pack_root(TGR_PK(TGR_PK_FRONT, rom));
  *size = h->size;
  return (unsigned char *)(h + 1);
}

/* ---- the builder */

static unsigned int s_done[64];
static int s_ndone;

/* whether the file was converted already, else marked */
static int FrontDone(unsigned int rom)
{
  int i;

  for (i = 0; i < s_ndone; i++) {
    if (s_done[i] == rom) {
      return 1;
    }
  }
  if (s_ndone < 64) {
    s_done[s_ndone++] = rom;
  }
  return 0;
}

/* a packed file, unpacked once; a demo's recording has its variables turned native too */
static void FrontPack(unsigned int rom, int ghost)
{
  FrontHead *h;
  int n;

  if (rom == 0 || FrontDone(rom)) {
    return;
  }
  n = BrRomReadSize(rom);
  tgr_pack_begin(TGR_PK(TGR_PK_FRONT, rom));
  h = (FrontHead *)tgr_pack_alloc(sizeof *h + n + 0x100);
  h->size = n;
  BrRomUnpack((unsigned char *)(h + 1), rom, 0);
#if TGR_REGION_EUR || TGR_REGION_JPN
  if (ghost) {                          /* the resyncs' variables, laid out natively after it */
    size_t runs = BrDemoVarsConvert((unsigned char *)(h + 1), n, 0);
    if (runs != 0) {
      BrDemoVarsConvert((unsigned char *)(h + 1), n, (unsigned char *)tgr_pack_alloc(runs + 8));
    }
  }
#endif
  tgr_pack_end(h);
}

/* The builder (tgr --convert): every file the front end loads. */
void tgr_conv_front(void)
{
  FrontPack(BR_ROM_BANK_A, 0);
  FrontPack(BR_ROM_BANK_B, 0);
  FrontPack(BR_ROM_LOGO_A, 0);
  FrontPack(BR_ROM_LOGO_B, 0);
  FrontPack(BR_ROM_DEMO_A, 1);
  FrontPack(BR_ROM_DEMO_B, 1);
  FrontPack(BR_ROM_DEMO_C, 1);
}
