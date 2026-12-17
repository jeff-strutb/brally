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
#include "tgr/mixer.h"

#define MIX_RATE   21998            /* output samples a second: the rates in the voices are in these */
#define MIX_CHUNK  220              /* output samples mixed at a time: one of the mixer's 10 ms ticks
                                       (music.c), so that however late its thread wakes, no voice runs
                                       further past its sample's end before the loop checks than it did
                                       on the console (its 0x100 bytes of silence after each sample);
                                       a late wake-up mixed in one piece played the data after a sample
                                       as a loud burst until the next check stopped it */
#define MIX_MAX    8192             /* the longest stretch mixed in one go (a stall is not caught up) */
#define MUSIC_MAX  16               /* the music voice table's size */
#define SFX_VOICES 5                /* the effects voices that sound (a sixth is kept, unmixed) */

typedef BrMixVoice Voice;

void BrMusicLoopSamples(void);      /* the game's end-of-sample checks (src/audio/music.c) */
void BrSfxLoopSamples(void);

static uint32_t s_last;             /* the clock when the last block was mixed */
static uint64_t s_owed;             /* ticks * MIX_RATE not yet made a whole sample */
static int s_sfx_odd;               /* the next output sample is the second of an effects step */
static int32_t s_sfx_l, s_sfx_r;    /* the effects' current step */

/* a voice's position moved on by its rate: whole samples into the pointer,
 * the fraction kept (the old 32.32 accumulator, with a pointer for its high word) */
static inline void advance(const int8_t **p, uint32_t *f, uint64_t rate)
{
    uint64_t t = (uint64_t)*f + (uint32_t)rate;
    *f = (uint32_t)t;
    *p += (rate >> 32) + (t >> 32);
}

/* the music voices of one channel, added into acc (stereo, interleaved) */
static void music_voices(int32_t *acc, int n, Voice *v, int count)
{
    int k, i;
    for (k = 0; k < count; k++) {
        const int8_t *p;
        uint32_t f;
        int32_t vol;
        if (v[k].rate == 0)
            continue;
        p = v[k].pos;
        f = v[k].frac;
        vol = v[k].vol;
        for (i = 0; i < n; i++) {
            advance(&p, &f, v[k].rate);
            acc[2 * i + (k & 1)] += vol * *p;
        }
        v[k].pos = p;
        v[k].frac = f;
    }
}

/* the effects voices: the first voice may have a second sample read
 * `second` bytes from its own and added to it (the engine's layers) */
static void sfx_voices(int32_t *acc, int n, Voice *v, int second)
{
    const int8_t *p[SFX_VOICES];
    uint32_t f[SFX_VOICES];
    int k, i;
    for (k = 0; k < SFX_VOICES; k++) {
        p[k] = v[k].pos;
        f[k] = v[k].frac;
    }
    for (i = 0; i < n; i++) {
        if (!s_sfx_odd) {
            int32_t l = 0, r = 0;
            for (k = 0; k < SFX_VOICES; k++) {
                int32_t s;
                if (v[k].rate == 0)
                    continue;
                advance(&p[k], &f[k], v[k].rate);
                s = *p[k];
                if (k == 0 && second != 0)
                    s += p[0][second];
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
    for (k = 0; k < SFX_VOICES; k++) {
        v[k].pos = p[k];
        v[k].frac = f[k];
    }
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
        sfx_voices(acc, n, (Voice *)sfx, second);
        for (i = 0; i < 2 * n; i++) {
            int32_t s = acc[i];
            lr[i] = (s < -32768 ? -32768 : s > 32767 ? 32767 : s) / 32768.0f;
        }
        tgr_audio_buffer(lr, n, MIX_RATE);
        frames -= n;
        if (frames > 0) {           /* between ticks, as the thread does after each */
            BrSfxLoopSamples();
            BrMusicLoopSamples();
        }
    }
}

/* ---- not sound: the helpers the original's assembly kept with the mixer ------- */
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
