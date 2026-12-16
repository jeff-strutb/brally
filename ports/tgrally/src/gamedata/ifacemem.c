/* ifacemem.c -- the interface memory pool: a bump allocator for front-end graphics and buffers
 */
#include "tgr/common.h"
#include "tgr/load.h"
#include "tgr/image.h"

/* -- declarations -- */
void BrFatal(char *msg);
void BrAllocPaintShopGfxMem(BrImage *img);
extern unsigned char *D_80272500;
extern unsigned char *D_8028DB80;
/* -- end declarations -- */

/* the pool: the cartridge's 0x3DC00 bytes of RAM (0x80096400..0x800D4000), here
 * a buffer of its own, and the top of what has been taken from it */
#define POOL_SIZE 0x3DC00
static unsigned char s_pool[POOL_SIZE] __attribute__((aligned(8)));
static unsigned char *s_top = s_pool;

/* WHAT IT DOES: Empty the interface memory pool: the next allocation starts
 * again at the bottom of its region. */
/* @implements 0x80242940 tgr BrIfaceMemReset */
void BrIfaceMemReset(void)
{
  s_top = s_pool;
}

/* WHAT IT DOES: Return the interface memory pool's current top, so a caller
 * can release everything allocated after this point later. */
/* @implements 0x80242954 tgr BrIfaceMemMark */
void *BrIfaceMemMark(void)
{
  return s_top;
}

/* WHAT IT DOES: Put the interface memory pool's top back to a mark taken
 * earlier, releasing everything allocated since. */
/* @implements 0x80242960 tgr BrIfaceMemRelease */
void BrIfaceMemRelease(void *mark)
{
  s_top = mark;
}

/* WHAT IT DOES: Take size bytes from the interface memory pool, 8-byte
 * aligned; running past the pool's end is fatal, with the sizes in the
 * message. */
/* @implements 0x8024296C tgr BrIfaceMemAlloc */
void *BrIfaceMemAlloc(int size)
{
  unsigned char *p;
  char msg[120];

  p = (unsigned char *)(((uintptr_t)s_top + 7) & ~(uintptr_t)7);
  s_top = p + size;
  if (s_top > s_pool + POOL_SIZE) {
    sprintf(msg, "Insufficient interface memory (need %d, have %d)", size, (int)(s_pool + POOL_SIZE - p));
    BrFatal(msg);
  }
  return p;
}

/* WHAT IT DOES: Give an interface image its RAM copy: take width x height x
 * depth / 8 bytes from the interface pool and decompress the ROM image into
 * it. A ROM image of any other size is reported and the game stops. The
 * original name is in its error message. */
/* @implements 0x80242B10 tgr BrAllocPaintShopGfxMem */
void BrAllocPaintShopGfxMem(BrImage *img)
{
  img->data = BrIfaceMemAlloc(img->w * img->h * img->siz >> 3);
  if (BrRomReadSize(img->rom) != img->w * img->h * img->siz >> 3) {
#if !TGR_REGION_JPN
    tgr_print("ERROR: AllocPaintShopGfxMem given image %dx%dx%d = %d bytes but uncompressed rom image is %d bytes\n",
                 img->w, img->h, img->siz, BrRomReadSize(img->rom));
#endif
    for (;;) {
    }
  }
  BrRomUnpack(img->data, img->rom, 0);
}

/* WHAT IT DOES: Set aside memory for the paint shop: its two car-texture
 * buffers and a 14,848-byte data buffer, all from the interface memory
 * pool. */
/* @implements 0x80214A3C tgr BrPaintShopMemInit */
void BrPaintShopMemInit(void)
{
  BrAllocPaintShopGfxMem(&BrImg_D0B0);
  BrAllocPaintShopGfxMem(&BrImg_D0E0);
#if !TGR_REGION_JPN
  tgr_print("Allocating %d bytes for data_buf...\n",0x3a00);
#endif
  D_80272500 = BrIfaceMemAlloc(0x3a00);
}

/* WHAT IT DOES: Set aside the 2 KB decal buffer from the interface memory
 * pool, then the paint shop's two car-texture buffers. */
/* @implements 0x80248F38 tgr BrDecalMemInit */
void BrDecalMemInit(void)
{
#if !TGR_REGION_JPN
  tgr_print("\nAllocating %d bytes for decal buffer...\n\n",0x800);
#endif
  D_8028DB80 = BrIfaceMemAlloc(0x800);
  BrAllocPaintShopGfxMem(&BrImg_D0B0);
  BrAllocPaintShopGfxMem(&BrImg_D0E0);
}
