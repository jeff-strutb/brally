/* io.c: the rest of what the game asks of the machine (tgr_os.h): the
 * cartridge's data, the picture shown, printing, and libm's sine table. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "pack.h"
#include "packrt.h"
#include "tgr_core.h"

#if TGR_REGION_EUR
int32_t  tgr_tv_type = 0;              /* PAL: Europe's console */
#else
int32_t  tgr_tv_type = 1;              /* NTSC */
#endif
unsigned long long tgr_clock_rate = 46875000;   /* the clock's ticks a second: the N64 counter's */

/* the display's control word: the mode's, then the special features'
 * changes (the renderer's VI stage reads it, tgr_vi_ctrl) */
static uint32_t s_vi_ctrl = 0x311E, s_vi_mode_aa = 0x100;

void tgr_video_mode(TgrVideoMode *mode)
{
    s_vi_ctrl = mode->regs[0];
    s_vi_mode_aa = s_vi_ctrl & 0x300;
}

void tgr_video_features(uint32_t f)
{
    if (f & 0x01) s_vi_ctrl |= 0x08;                  /* OS_VI_GAMMA_ON */
    if (f & 0x02) s_vi_ctrl &= ~0x08u;
    if (f & 0x04) s_vi_ctrl |= 0x04;                  /* OS_VI_GAMMA_DITHER_ON */
    if (f & 0x08) s_vi_ctrl &= ~0x04u;
    if (f & 0x10) s_vi_ctrl |= 0x10;                  /* OS_VI_DIVOT_ON */
    if (f & 0x20) s_vi_ctrl &= ~0x10u;
    if (f & 0x40) {                                   /* OS_VI_DITHER_FILTER_ON: and anti-alias */
        s_vi_ctrl |= 0x10000;                         /* with resampling, always fetching */
        s_vi_ctrl &= ~0x300u;
    }
    if (f & 0x80) {
        s_vi_ctrl &= ~0x10000u;
        s_vi_ctrl = (s_vi_ctrl & ~0x300u) | s_vi_mode_aa;
    }
}

uint32_t tgr_vi_ctrl(void) { return s_vi_ctrl; }

/* ---- the picture ------------------------------------------------------------ */
void tgr_video_show(void *fb)
{
    tgr_gfx_swap(fb);
}

/* ---- the cartridge ---------------------------------------------------------- */
/* Only a conversion reads the cartridge (tgr --convert, os/pack.c); the game
 * in play has its data converted already (pack.h) and the raw data is not
 * there. */
void tgr_rom_read(uint32_t off, void *dst, uint32_t n)
{
    uint64_t lo = TGR_ROMDATA_BASE, hi, base = off & 0x0FFFFFFF, a = base, b = a + n;
    if (!tgr_romdata) {
        fprintf(stderr, "tgr: the cartridge's data is read only by --convert (ROM %08X, %u bytes)\n", off, n);
        abort();
    }
    hi = lo + (uint64_t)(tgr_romdata_end - tgr_romdata);
    memset(dst, 0, n);
    if (a < lo)
        a = lo;
    if (b > hi)
        b = hi;
    if (a < b)
        memcpy((uint8_t *)dst + (a - base), tgr_romdata + (a - lo), (size_t)(b - a));
}


/* ---- printing ---------------------------------------------------------------- */
void tgr_print(const char *fmt, ...)
{
    va_list ap;
    if (!getenv("TGR_LOG"))
        return;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

/* ---- libm: sins / coss through libultra's table (in the ROM's data) ---------- */
/* the quarter wave, 0x400 entries (an unnamed table in the cartridge's .data),
 * converted into the pack (a startup file of its own: the last number of the
 * kind) and copied here at start-up as the host's integers */
#define TGR_PK_SIN TGR_PK(TGR_PK_STARTUP, 0xFFFFFF)
static int16_t s_sin[0x400];

void tgr_conv_sin(void)
{
    uint8_t raw[2 * 0x400];
    int16_t *t;
    int i;
    tgr_rom_read(TGR_DATA_ROM + (TGR_AT(802A4C10) - TGR_DATA_VA), raw, sizeof raw);
    tgr_pack_begin(TGR_PK_SIN);
    t = (int16_t *)tgr_pack_alloc(sizeof s_sin);
    for (i = 0; i < 0x400; i++)
        t[i] = (int16_t)tgr_rd16(raw + 2 * i);
    tgr_pack_end(t);
}

void tgr_sin_init(void)
{
    const int16_t *t = (const int16_t *)tgr_pack_root(TGR_PK_SIN);
    if (t)
        memcpy(s_sin, t, sizeof s_sin);
}

int16_t sins(uint16_t x)
{
    uint16_t v = (x >> 4) & 0xFFFF;
    int16_t r;
    if (v & 0x400)
        r = s_sin[0x3FF - (v & 0x3FF)];
    else
        r = s_sin[v & 0x3FF];
    if (v & 0x800)
        return (int16_t)-r;
    return r;
}

int16_t coss(uint16_t x)
{
    return sins((uint16_t)(x + 0x4000));
}
