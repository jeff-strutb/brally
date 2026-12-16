/* mixer.h -- the sound mixer's voices, shared by the music player, the
 * sound effects and the platform's mixer (platform/audio/mixer.c).
 *
 * A voice plays an 8-bit sample: its position is a pointer into the sample
 * and a fraction, advanced each output sample by a 32.32 rate (0 is a
 * silent voice).  The music voices (D_802A4798, one per module channel)
 * carry their level in vol; an effects voice (D_802A4920) carries left << 16
 * | right in vol, which the effects code scales from baseVol.
 */
#ifndef TGR_MIXER_H
#define TGR_MIXER_H

typedef struct BrMixVoice {
    const signed char *pos;     /* the next sample */
    unsigned int frac;          /* and how far on (1/2^32) */
    unsigned long long rate;    /* the step per output sample, 32.32; 0 = silent */
    int vol;
    int baseVol;
} BrMixVoice;

typedef struct BrSampleLoop {   /* where an effects voice's sample is */
    const signed char *start;
    unsigned int len;           /* its length (or end) */
    unsigned int loop;          /* the loop length; 0 = the sample does not loop */
} BrSampleLoop;

#define BR_MIX_MUSIC_VOICES 16
#define BR_MIX_SFX_VOICES   6

extern BrMixVoice D_802A4798[BR_MIX_MUSIC_VOICES];   /* the music's, one per channel */
extern BrMixVoice D_802A4920[BR_MIX_SFX_VOICES];     /* the effects' */
extern BrSampleLoop D_80378F50[BR_MIX_SFX_VOICES];     /* each effects voice sample */
extern short D_802A4A08[];                            /* silence: where an idle voice points */

#endif
