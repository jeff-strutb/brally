/* mixer.c: the game's sound mixer, natively.
 *
 * The music player (src/audio/music.c) keeps its voices in game memory: a
 * position, a rate (a 32.32 step per output sample, 0 for an idle voice),
 * and a volume, over 8-bit samples that lie in the game's data.  Each time
 * its thread wakes it calls BrMixBlock, which mixes what has played since
 * the last call (the elapsed time at the mixer's rate) straight into the
 * host's output: the music voices (even ones the left channel, odd ones the
 * right) and the effects voices, summed and clamped to 16 bits.  There is no
 * buffer the game shares with the output, and no hardware to read it.
 *
 * The effects voices step once for every two output samples, so a sample
 * at rate 1.0 is an 11 kHz sample held for two. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "tgr_core.h"

#define MIX_RATE   21998            /* output samples a second: the rates in the voices are in these */
#define MIX_CHUNK  1024             /* output samples mixed at a time */
#define MIX_MAX    8192             /* the longest stretch mixed in one go (a stall is not caught up) */
#define MUSIC_MAX  16               /* the music voice table's size */
#define SFX_VOICES 5                /* the effects voices that sound (a sixth is kept, unmixed) */

typedef struct {            /* a mixer voice in game memory (0x18 bytes) */
    uint32_t pos;           /* 0x00  sample address: the accumulator's high word */
    uint32_t frac;          /* 0x04  its low word */
    uint64_t rate;          /* 0x08 */
    int32_t  vol;           /* 0x10  music: the level; effects: left << 16 | right */
    int32_t  baseVol;       /* 0x14 */
} Voice;

static inline uint64_t acc_of(const Voice *v) { return (uint64_t)v->pos << 32 | v->frac; }
static inline void acc_set(Voice *v, uint64_t a) { v->pos = (uint32_t)(a >> 32); v->frac = (uint32_t)a; }
static inline int32_t smp_at(uint32_t addr) { return (int8_t)*TGR_PTR(uint8_t *, addr); }
static inline int32_t smp(uint64_t a) { return smp_at((uint32_t)(a >> 32)); }

static uint32_t s_last;             /* the clock when the last block was mixed */
static uint64_t s_owed;             /* ticks * MIX_RATE not yet made a whole sample */
static int s_sfx_odd;               /* the next output sample is the second of an effects step */
static int32_t s_sfx_l, s_sfx_r;    /* the effects' current step */

/* the music voices of one channel, added into acc (stereo, interleaved) */
static void music_voices(int32_t *acc, int n, Voice *v, int count)
{
    int k, i;
    for (k = 0; k < count; k++) {
        uint64_t a;
        int32_t vol;
        if (v[k].rate == 0)
            continue;
        a = acc_of(&v[k]);
        vol = v[k].vol;
        for (i = 0; i < n; i++) {
            a += v[k].rate;
            acc[2 * i + (k & 1)] += vol * smp(a);
        }
        acc_set(&v[k], a);
    }
}

/* the effects voices: the first voice may have a second sample read
 * `second` bytes from its own and added to it (the engine's layers) */
static void sfx_voices(int32_t *acc, int n, Voice *v, uint32_t second)
{
    uint64_t a[SFX_VOICES];
    int k, i;
    for (k = 0; k < SFX_VOICES; k++)
        a[k] = acc_of(&v[k]);
    for (i = 0; i < n; i++) {
        if (!s_sfx_odd) {
            int32_t l = 0, r = 0;
            for (k = 0; k < SFX_VOICES; k++) {
                int32_t s;
                if (v[k].rate == 0)
                    continue;
                a[k] += v[k].rate;
                s = smp(a[k]);
                if (k == 0 && second != 0)
                    s += smp_at(second + (uint32_t)(a[0] >> 32));
                l += (int32_t)((uint32_t)v[k].vol >> 16) * s;
                r += (int32_t)((uint32_t)v[k].vol & 0xFFFF) * s;
            }
            s_sfx_l = l;
            s_sfx_r = r;
        }
        s_sfx_odd ^= 1;
        acc[2 * i] += s_sfx_l;
        acc[2 * i + 1] += s_sfx_r;
    }
    for (k = 0; k < SFX_VOICES; k++)
        acc_set(&v[k], a[k]);
}

void BrMixStart(void)
{
    s_last = tgr_clock();
    s_owed = 0;
    s_sfx_odd = 0;
    s_sfx_l = s_sfx_r = 0;
}

/* mix the time since the last call: music voices (count of them), effects
 * voices, the effects' second source (0: none) */
void BrMixBlock(void *music, int count, void *sfx, int second)
{
    uint32_t now = tgr_clock();
    int32_t acc[2 * MIX_CHUNK];
    float lr[2 * MIX_CHUNK];
    int frames, i;
    s_owed += (uint64_t)(uint32_t)(now - s_last) * MIX_RATE;
    s_last = now;
    frames = (int)(s_owed / 46875000ull);
    s_owed %= 46875000ull;
    if (frames > MIX_MAX)
        frames = MIX_MAX;
    if (count > MUSIC_MAX)
        count = MUSIC_MAX;
    while (frames > 0) {
        int n = frames < MIX_CHUNK ? frames : MIX_CHUNK;
        memset(acc, 0, (size_t)n * 2 * sizeof acc[0]);
        music_voices(acc, n, (Voice *)music, count);
        sfx_voices(acc, n, (Voice *)sfx, (uint32_t)second);
        for (i = 0; i < 2 * n; i++) {
            int32_t s = acc[i];
            lr[i] = (s < -32768 ? -32768 : s > 32767 ? 32767 : s) / 32768.0f;
        }
        tgr_audio_buffer(lr, n, MIX_RATE);
        frames -= n;
    }
}

/* ---- not sound: the helpers the original's assembly kept with the mixer ------- */
/* BrCopy16: two doublewords, from an original address */
void BrCopy16(void *dst, unsigned int src)
{
    memcpy(dst, TGR_PTR(void *, src), 16);
}

/* BrFill64: the value doubled into a doubleword, 64 bytes at a time */
void BrFill64(void *dst, int n, int value)
{
    uint8_t *p = (uint8_t *)dst;
    uint32_t len = ((uint32_t)n + 0x3F) & 0xFFC0;
    uint32_t i;
    if (len == 0)
        len = 0x10000;              /* the loop runs until it wraps back round */
    for (i = 0; i < len; i += 4)
        tgr_wr32(p + i, (uint32_t)value);
}

/* BrFloatToInt: trunc.w.s, an invalid result 0x7FFFFFFF */
int BrFloatToInt(float f)
{
    if (!(f > -2147483648.0f && f < 2147483648.0f))
        return 0x7FFFFFFF;
    return (int)f;
}
