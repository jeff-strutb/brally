/* music.c -- the module music player
 */
#include <stdlib.h>
#include "tgr/common.h"
#include "tgr/mixer.h"
#include "../../platform/os/pack.h"

/* -- declarations -- */
typedef struct BrModChan {      /* one module channel, 0x18 bytes */
  unsigned long long target;    /* 0x00  the tone portamento's target rate */
  short porta;                  /* 0x08  rate step per tick */
  short slide;                  /* 0x0A  volume step per tick */
  unsigned char note;           /* 0x0C */
  unsigned char smp;            /* 0x0D  the playing instrument, 0 none */
  unsigned char vol;            /* 0x0E  0..64 */
  unsigned char fx;             /* 0x0F */
  unsigned char param;          /* 0x10 */
  unsigned char inst;           /* 0x11  the row's instrument */
  unsigned char arp[3];         /* 0x12  arpeggio notes */
  unsigned char arpIdx;         /* 0x15 */
  unsigned char arpOn;          /* 0x16 */
  char pad17;
} BrModChan;
typedef struct BrModState {
  unsigned short x0;                   /* 0x00  ticks per row */
  unsigned short x2;                   /* 0x02  ticks left in the row */
  unsigned short x4;                   /* 0x04  rows left in the pattern */
  char pad06[2];
  unsigned char *order;         /* the order list */
  unsigned char *row;           /* the next packed row */
  unsigned char x10;            /* order position */
  unsigned char len;            /* orders in the song */
  unsigned char restart;
} BrModState;
extern BrModChan D_80378DD0[];
extern BrModState D_80378FA0;
int BrModLoad(unsigned char *xm, unsigned char *buf);
unsigned int BrRomUnpack(unsigned char *dst, unsigned int rom, void *s);
int BrRomReadSize(int rom);
unsigned char *BrModRowRead(unsigned char *p);
void BrModReset(void);
extern int D_802A49C0;
extern unsigned char D_80378FB2;      /* D_80378FA0.restart, declared on its own */
extern unsigned char *D_803789D0[];     /* the module's patterns (row count at +5, rows at +9) */
extern int D_80378F98;
extern float D_802A49D4[12];
typedef struct BrSample {       /* a module instrument's sample header; 8-bit data follows at +0x28 */
  unsigned int len;             /* 0x00  the sample's length */
  int x4;                       /* that overruns its sample mixes these bytes */
  unsigned int loopLen;         /* 0x08 */
  unsigned char vol;            /* 0x0C  0..64 */
  char pad0d;
  unsigned char loops;          /* 0x0E */
  char pad0f;
  signed char relNote;          /* 0x10 */
} BrSample;
extern BrSample *D_803787D0[];  /* by instrument number - 1 */
extern unsigned long long D_80379568[10][12];
extern unsigned long long tgr_clock_rate;
void BrMixStart(void);
void BrMixBlock(void *music, int count, void *sfx, int second);   /* platform/audio/mixer.c */
extern int D_802A49B0;                  /* the engine sound's second sample source, bytes from the first (0: none) */
void BrNoteRatesInit(void);
void BrMusicThread(void *arg);
extern unsigned char D_802A49C4;        /* music volume */
extern unsigned char D_802A49C8;        /* music fade */
extern unsigned char D_802A49CC;        /* effects volume */
extern unsigned char D_802A49D0;        /* effects fade */
void BrMusicLoopSamples(void);
void BrModTick(void);
void BrSfxLoopSamples(void);
void BrRumbleUpdate(int);
/* -- end declarations -- */

#define LE16(p) ((p)[1] * 0x100 + (p)[0])
#define LE32(p) ((p)[0] + (p)[1] * 0x100 + (p)[2] * 0x10000 + (p)[3] * 0x1000000)

/* WHAT IT DOES (the builder runs it, BrModPack): Load a FastTracker II module into the player: song
 * length, restart, channels and speed from the header, the order list
 * copied to the front of buf, then every pattern (header and packed rows)
 * copied word-aligned behind it with its address in the pattern table,
 * then every instrument's first sample: its 0x28-byte header copied, its
 * delta-coded 8-bit data decoded, and 0x4B0 bytes appended -- silence for
 * a one-shot sample, the loop repeated for a forward loop (16-bit and
 * ping-pong samples are refused).  Prints its progress.
 * The pattern walk has its own pointer, handed to p for the instruments;
 * the order count is re-read from the state struct each pass; the restart
 * byte is stored through its own symbol and read back through the struct;
 * the 0x28-byte header loop counts from its own initialiser (so IDO does
 * not unroll it) and the instrument types are a switch. */
/* @implements 0x80256720 tgr BrModLoad */
int BrModLoad(unsigned char *xm, unsigned char *buf)
{
  unsigned char *src;
  unsigned int i;
  unsigned char *p;
  unsigned char *q;
  unsigned int npat;
  unsigned int ninst;
  unsigned int j;
  int acc;
  unsigned char type;
  unsigned int len;
  unsigned char *pat;
  unsigned char *start;

  start = buf;
  D_80378FA0.order = buf;
  D_80378FA0.len = xm[0x40];
  src = xm + 0x50;
  D_80378FA0.x0 = xm[0x4c];
  D_802A49C0 = xm[0x44];
  for (i = 0; i < D_80378FA0.len; i++) {
    *buf++ = *src++;
  }
  buf = (unsigned char *)(((uintptr_t)buf + 3) & ~(uintptr_t)3);
  tgr_print("Length = %d\n", D_80378FA0.len);
  D_80378FB2 = xm[0x42];
  tgr_print("Restartfrom = %d\n", D_80378FA0.restart);
  npat = xm[0x46];
  tgr_print("%d Patterns found\n", npat);
  ninst = xm[0x48];
  tgr_print("%d Instruments found\n", ninst);
  pat = xm + 0x3c + LE32(xm + 0x3c);
  for (i = 0; i < npat; i++) {
    D_803789D0[i] = buf;
    len = LE16(pat + 7) + LE32(pat);
    src = pat;
    for (j = 0; j < len; j++) {
      *buf++ = *src++;
    }
    pat = pat + (LE16(pat + 7) + LE32(pat));
  }
  p = pat;
  buf = (unsigned char *)(((uintptr_t)buf + 3) & ~(uintptr_t)3);
  tgr_print("Now doSamples");
  for (i = 0; i < ninst; i++) {
    tgr_print(".");
    q = p + LE32(p);
    if (p[0x1b] > 0) {
      len = LE32(q);
      D_803787D0[i] = (BrSample *)buf;
      for (src = q, j = 0; j < 0x28; j++) {
        *buf++ = *src++;
      }
      D_803787D0[i]->len = LE32(q);
      D_803787D0[i]->loopLen = LE32(q + 8);
      src = q + 0x28;
      acc = 0;
      for (j = 0; j < len; j++) {
        acc = *src++ + acc;
        *buf++ = acc;
      }
      type = q[0xe];
      switch (type) {
      case 0:
        for (j = 0; j < 0x4b0; j++) *buf++ = 0;
        break;
      case 1:
        src = buf - LE32(q + 8);
        for (j = 0; j < 0x4b0; j++) {
          *buf++ = *src++;
        }
        break;
      default:
        tgr_print("WANKER fuck off no 16bit, no Ping fucking pong\n");
        break;
      }
      buf = (unsigned char *)(((uintptr_t)buf + 3) & ~(uintptr_t)3);
      p = q + len + 0x28;
    } else {
      D_803787D0[i] = 0;
      p = q;
    }
  }
  tgr_print("\n\nSample Space used = %d bytes\n", buf - start);
  return buf - start;
}

/* A module as the builder made of it: what BrModLoad leaves in the player's tables, as
 * offsets into the data that follows (the order list, the patterns, the instruments'
 * samples).  The game installs it as it is (BrModInstall). */
typedef struct BrModImage {
  unsigned int size;                    /* bytes of data after the header */
  unsigned int order;                   /* the order list's offset */
  unsigned short x0;                    /* ticks per row */
  unsigned char len;                    /* orders in the song */
  unsigned char restart;
  unsigned char chans;                  /* music channels (D_802A49C0) */
  unsigned char npat;
  unsigned char ninst;
  unsigned char pad;
  unsigned int pat[256];                /* each pattern's offset */
  unsigned int inst[128];               /* each instrument's sample header's offset, 0 none */
} BrModImage;

/* The module in the file at rom, unpacked and loaded as the player loads one, kept in the
 * pack as it came out (the builder; id TGR_PK(TGR_PK_STARTUP, rom)).  The player's own
 * tables are left as they were. */
void BrModPack(unsigned int rom)
{
  enum { SCRATCH = 310000 };
  BrModState savedState;
  unsigned char *savedPat[256];
  void *savedInst[128];
  int savedChans;
  unsigned char *xm;
  unsigned char *scratch;
  BrModImage *img;
  int n;
  int size;
  int i;

  n = BrRomReadSize(rom);
  xm = (unsigned char *)malloc(n);
  scratch = (unsigned char *)calloc(1, SCRATCH);   /* (zeroed: the gaps between the samples are in the pack) */
  BrRomUnpack(xm, rom, 0);
  memcpy(&savedState, &D_80378FA0, sizeof savedState);
  memcpy(savedPat, D_803789D0, sizeof savedPat);
  memcpy(savedInst, D_803787D0, sizeof savedInst);
  savedChans = D_802A49C0;
  size = BrModLoad(xm, scratch);
  tgr_pack_begin(TGR_PK(TGR_PK_STARTUP, rom));
  img = (BrModImage *)tgr_pack_alloc(sizeof *img + size);
  img->size = size;
  img->order = D_80378FA0.order - scratch;
  img->x0 = D_80378FA0.x0;
  img->len = D_80378FA0.len;
  img->restart = D_80378FB2;
  img->chans = D_802A49C0;
  img->npat = xm[0x46];
  img->ninst = xm[0x48];
  for (i = 0; i < img->npat; i++) {
    img->pat[i] = D_803789D0[i] - scratch;
  }
  for (i = 0; i < img->ninst && i < 128; i++) {
    img->inst[i] = D_803787D0[i] == 0 ? 0 : (unsigned char *)D_803787D0[i] - scratch;
  }
  memcpy(img + 1, scratch, size);
  tgr_pack_end(img);
  memcpy(&D_80378FA0, &savedState, sizeof savedState);
  memcpy(D_803789D0, savedPat, sizeof savedPat);
  memcpy(D_803787D0, savedInst, sizeof savedInst);
  D_802A49C0 = savedChans;
  free(scratch);
  free(xm);
}

/* Load a module into the player from its image in the pack: the order list, the patterns
 * and the samples where BrModLoad would have put them. */
static void BrModInstall(const BrModImage *img)
{
  unsigned char *data;
  int i;

  data = (unsigned char *)(img + 1);
  D_80378FA0.order = data + img->order;
  D_80378FA0.len = img->len;
  D_80378FA0.x0 = img->x0;
  D_802A49C0 = img->chans;
  D_80378FB2 = img->restart;
  for (i = 0; i < img->npat; i++) {
    D_803789D0[i] = data + img->pat[i];
  }
  for (i = 0; i < img->ninst && i < 128; i++) {
    D_803787D0[i] = img->inst[i] == 0 ? 0 : (BrSample *)(data + img->inst[i]);
  }
}

/* WHAT IT DOES: Build the mixer's note-rate table: for ten octaves of the
 * twelve note frequencies, the 32.32 fixed-point sample step relative to
 * the mixer's base rate. */
/* @implements 0x80256C2C tgr BrNoteRatesInit */
void BrNoteRatesInit(void)
{
  int oct;
  int n;
  double r;

  for (oct = 0; oct < 10; oct++) {
    for (n = 0; n < 12; n++) {
      r = D_802A49D4[n] * (1 << oct) * 0.0625;
      D_80379568[oct][n] = tgr_f2ull(r / 261.7 * 0.3801709246295118 * 4294967296.0);
    }
  }
}

/* WHAT IT DOES: Keep the music voices' samples looping: a channel with an
 * instrument whose voice has run past the end of the sample jumps back by
 * the loop length, or falls silent if the sample does not loop.
 * The instrument number is an int, and the sample is indexed from the
 * table at each use rather than held in a pointer, so the end address is
 * the busier web and is coloured first, as the ROM has it (v1), and the
 * sample address second (a2). */
/* @implements 0x80256D3C tgr BrMusicLoopSamples */
void BrMusicLoopSamples(void)
{
  int i;
  int n;
  const signed char *end;

  for (i = 0; i < D_802A49C0; i++) {
    n = D_80378DD0[i].smp;
    if (n != 0) {
      end = (const signed char *)D_803787D0[n - 1] + D_803787D0[n - 1]->len + 0x28;
      if (end < D_802A4798[i].pos) {
        if (D_803787D0[n - 1]->loops == 0) {
          D_802A4798[i].rate = 0;
        } else {
          D_802A4798[i].pos -= D_803787D0[n - 1]->loopLen;
        }
      }
    }
  }
}

/* WHAT IT DOES: Read one packed pattern row (FastTracker II packing: a
 * byte with the top bit set says which of note, instrument, volume, effect
 * and parameter follow; otherwise all five are there) into every channel:
 * a note restarts its instrument's sample at the note's rate (relative
 * note added), a new instrument without a volume plays at 64; then set up
 * the row's effect -- arpeggio, portamento up/down, tone portamento toward
 * the note (no restart), volume slide, set volume, pattern break, speed --
 * and the voice's volume from the channel's and the instrument's.
 * Returns the next row.  The bytes are chained into the channel first and
 * sign-extended into the locals (lbu, then sll/sra); the channel is
 * indexed, not a pointer, so the count is read once.
 * Source facts: note, fx, param and inst are zeroed at the top of each
 * row in that order (fx's and param's zeros are dead, but the order of
 * first mention gives the ROM's colours a2, a3, t0, t1, then flags t2 and
 * the byte t3); the unused locals give the 0x48 frame.  The arpeggio
 * stores arpOn = 1: the constant is a web uopt does not colour, but it
 * interferes with the loop-wide webs and keeps the row pointer, offset
 * and end constrained.  A note takes inst = smp = the channel's
 * instrument and indexes the sample table with inst, so the byte is one
 * web (t3) and the sample pointer takes t0; the voice is addressed
 * before its sample is loaded (s0 before s1), and case 0's note byte and
 * case 15's parameter are masked with & 0xff. */
/* @implements 0x80256DEC tgr BrModRowRead */
unsigned char *BrModRowRead(unsigned char *p)
{
  int i;
  signed char flags;
  signed char note;
  unsigned char inst;
  signed char fx;
  signed char param;
  unsigned int smp;
  int unuseds;
  BrMixVoice *v;
  int n;
  int unused[3];
  unsigned long long target;

  for (i = 0; i < D_802A49C0; i++) {
    note = 0;
    fx = 0;
    param = 0;
    inst = 0;
    flags = *p++;
    if (flags < 0) {
      if (flags & 1) {
        note = D_80378DD0[i].note = *p++;
      }
      if (flags & 2) {
        inst = D_80378DD0[i].inst = *p++;
      }
      if (flags & 4) {
        D_80378DD0[i].vol = *p++;
      } else if (note != 0) {
        D_80378DD0[i].vol = 64;
      }
      if (flags & 8) {
        fx = D_80378DD0[i].fx = *p++;
      } else {
        fx = 0;
      }
      if (flags & 0x10) {
        param = D_80378DD0[i].param = *p++;
      } else {
        param = 0;
      }
    } else {
      note = D_80378DD0[i].note = flags;
      inst = D_80378DD0[i].inst = *p++;
      D_80378DD0[i].vol = *p++;
      fx = D_80378DD0[i].fx = *p++;
      param = D_80378DD0[i].param = *p++;
    }
    if (note != 0) {
      D_80378DD0[i].note--;
    }
    if (inst != 0 && D_80378DD0[i].vol == 0) {
      D_80378DD0[i].vol = 64;
    }
    D_80378DD0[i].porta = 0;
    D_80378DD0[i].slide = 0;
    smp = D_80378DD0[i].smp;
    D_80378DD0[i].arpOn = 0;
    switch (fx) {
    case 0:
      if (param != 0) {
        n = D_80378DD0[i].note & 0xff;
        D_80378DD0[i].arp[1] = n + (unsigned)(param >> 4 & 0xf);
        D_80378DD0[i].arp[2] = n + (unsigned)(param & 0xf);
        D_80378DD0[i].arpOn = 1;
        D_80378DD0[i].arp[0] = n;
      }
      break;
    case 1:
      D_80378DD0[i].porta = D_80378DD0[i].param;
      D_80378DD0[i].target = 0;
      break;
    case 2:
      D_80378DD0[i].porta = -D_80378DD0[i].param;
      D_80378DD0[i].target = 0;
      break;
    case 3:
      if (smp != 0) {
        D_80378DD0[i].porta = D_80378DD0[i].param;
        note = 0;
        n = D_80378DD0[i].note + D_803787D0[smp - 1]->relNote;
        D_80378DD0[i].target = target = (&D_80379568[0][0])[n & 0xffff];
        if (D_802A4798[i].rate > target) {
          D_80378DD0[i].porta = -D_80378DD0[i].porta;
        }
      }
      break;
    case 6:
    case 10:
      if (D_80378DD0[i].param & 0xf0) {
        D_80378DD0[i].slide = D_80378DD0[i].param >> 4 & 0xf;
      } else {
        D_80378DD0[i].slide = -(D_80378DD0[i].param & 0xf);
      }
      break;
    case 12:
      D_80378DD0[i].vol = param;
      break;
    case 13:
      D_80378FA0.x4 = 0;
      break;
    case 15:
      D_80378FA0.x2 = D_80378FA0.x0 = D_80378DD0[i].param & 0xff;
      break;
    }
    if (note != 0) {
      v = &D_802A4798[i];
      D_80378DD0[i].arpIdx = 0;
      v->frac = 0;
      inst = D_80378DD0[i].smp = D_80378DD0[i].inst;
      v->pos = (const signed char *)D_803787D0[inst - 1] + 0x28;
      n = D_80378DD0[i].note + D_803787D0[inst - 1]->relNote;
      smp = D_80378DD0[i].smp;
      v->rate = (&D_80379568[0][0])[n & 0xffff];
    }
    if (smp != 0) {
      D_802A4798[i].baseVol = (D_803787D0[smp - 1]->vol * D_80378DD0[i].vol) >> 6;
    }
  }
  return p;
}

/* WHAT IT DOES: Reset the module player: playback state flags, and every
 * channel's position, two per-channel bytes (0 and 64, a centred pan or
 * volume). */
/* @implements 0x802571AC tgr BrModReset */
void BrModReset(void)
{
  int i;

  D_80378FA0.x2 = 1;
  D_80378FA0.x4 = 0;
  D_80378FA0.x10 = 0xff;
  for (i = 0; i < D_802A49C0; i++) {
    D_80378DD0[i].smp = 0;
    D_80378DD0[i].vol = 0x40;
    D_80378DD0[i].target = 0;
  }
}

/* -- declarations: BrModTick -- */
extern int D_802A4A04;
/* -- end declarations -- */

/* WHAT IT DOES: One tick of the module player: when the row's ticks run
 * out, start the next row (moving to the next order's pattern when the
 * pattern ends, wrapping to the restart order) and read it; then for every
 * channel step the arpeggio through its three notes, slide the rate by
 * the portamento in period space (period = K / rate, clamped at 1; a tone
 * portamento stops at its target), and slide the volume within 0..64.
 * The arpeggio index is bumped and masked in two stores; the target test
 * puts the clamping arm first.  The arpeggio note is an unsigned short
 * local read through the index in place, so the allocator colours it
 * before anything else in that block (the ROM's v1). */
/* @implements 0x8025721C tgr BrModTick */
void BrModTick(void)
{
  int i;
  unsigned char *pat;
  int idx;                       /* unused: the ROM's frame keeps its home */
  long long per;
  short v;
  unsigned int smp;
  long long r;
  unsigned short n;

  if (--D_80378FA0.x2 == 0) {
    D_80378FA0.x2 = D_80378FA0.x0;
    if (D_80378FA0.x4 == 0) {
      D_802A4A04 = 0;
      if (++D_80378FA0.x10 == D_80378FA0.len) {
        D_80378FA0.x10 = D_80378FA0.restart;
      }
      pat = D_803789D0[D_80378FA0.order[D_80378FA0.x10]];
      D_80378FA0.row = pat + 9;
      D_80378FA0.x4 = pat[5];
    }
    D_80378FA0.x4--;
    D_80378FA0.row = BrModRowRead(D_80378FA0.row);
  }
  for (i = 0; i < D_802A49C0; i++) {
    smp = D_80378DD0[i].smp;
    if (D_80378DD0[i].arpOn != 0 && smp != 0 && D_802A4798[i].rate != 0) {
      n = D_80378DD0[i].arp[D_80378DD0[i].arpIdx] + D_803787D0[smp - 1]->relNote;
      D_802A4798[i].rate = (&D_80379568[0][0])[n];
      D_80378DD0[i].arpIdx++;
      D_80378DD0[i].arpIdx &= 3;
    }
    if (D_80378DD0[i].porta != 0 && D_802A4798[i].rate != 0) {
      per = 0xEE9FCFF0B5ULL / D_802A4798[i].rate;
      per -= D_80378DD0[i].porta;
      if (per < 1) {
        per = 1;
      }
      if (D_80378DD0[i].target != 0) {
        r = 0xEE9FCFF0B5LL / per;
        if (D_80378DD0[i].porta < 0) {
          if (r < D_80378DD0[i].target) {
            r = D_80378DD0[i].target;
          }
        } else if (r > D_80378DD0[i].target) {
          r = D_80378DD0[i].target;
        }
        D_802A4798[i].rate = r;
      } else {
        D_802A4798[i].rate = 0xEE9FCFF0B5LL / per;
      }
    }
    if (D_80378DD0[i].slide != 0) {
      v = D_80378DD0[i].vol + D_80378DD0[i].slide;
      if (v < 0) {
        v = 0;
      } else if (v > 64) {
        v = 64;
      }
      D_80378DD0[i].vol = v;
      if (smp != 0) {
        D_802A4798[i].baseVol = (D_803787D0[smp - 1]->vol * D_80378DD0[i].vol) >> 6;
      }
    }
  }
}

/* WHAT IT DOES: Bring up the music player: start the 10 ms tick the mixer
 * thread wakes on, silence every music and sound voice, build the instrument
 * and note-rate tables, reset the module player, start the mixer's clock and
 * the mixer thread. */
/* @implements 0x802575C4 tgr BrMusicInit */
void BrMusicInit(const void *module)
{
  int i;
  int j;

  tgr_audio_tick(10000);
  for (i = 0; i < D_802A49C0; i++) {
    D_802A4798[i].pos = (const signed char *)D_802A4A08;
    D_802A4798[i].rate = 0;
    D_802A4798[i].baseVol = 0x20;
  }
  for (j = 0; j < 6; j++) {
    D_802A4920[j].pos = (const signed char *)D_802A4A08;
    D_802A4920[j].rate = 0;
    D_802A4920[j].baseVol = 0x20;
  }
  tgr_print("Creating I entries\n");
  BrModInstall((const BrModImage *)module);
  tgr_print("Creating Note Frequency entries\n");
  BrNoteRatesInit();
  tgr_print("Starting Mod\n");
  BrModReset();
  D_80378F98 = 1;
  BrMixStart();
  tgr_audio_start(BrMusicThread);
}

/* WHAT IT DOES: Stop the music: halt the module player and silence every
 * music voice and channel. */
/* @implements 0x802578F4 tgr BrMusicStop */
void BrMusicStop(void)
{
  int i;

  D_80378F98 = 0;
  for (i = 0; i < D_802A49C0; i++) {
    D_802A4798[i].pos = (const signed char *)D_802A4A08;
    D_802A4798[i].rate = 0;
    D_802A4798[i].baseVol = 0;
    D_80378DD0[i].smp = 0;
  }
}

/* WHAT IT DOES: Start a piece of music: builds its instrument entries,
 * starts the module player and sets every channel to its starting volume. */
/* @implements 0x80257964 tgr BrMusicStart */
void BrMusicStart(const void *module)
{
  int i;

  tgr_print("Creating I entries\n");
  BrModInstall((const BrModImage *)module);
  tgr_print("Starting Mod\n");
  BrModReset();
  D_80378F98 = 1;
  for (i = 0; i < D_802A49C0; i++) {
    D_802A4798[i].baseVol = 0x20;
  }
}

/* WHAT IT DOES: Find a free sound-effect voice: the first of the six that
 * is silent, or -1 when all are playing. */
/* @implements 0x802579F4 tgr BrSfxFreeVoice */
short BrSfxFreeVoice(void)
{
  int i;

  for (i = 0; i < 6; i++) {
    if (D_802A4920[i].rate == 0) {
      return i;
    }
  }
  return -1;
}

/* WHAT IT DOES: Start a sample on a sound-effect voice: record the
 * sample's start, length and loop length, and set the voice playing from the
 * start at rate 1.0 (32.32 fixed point), volume 0, both pans 0x20. */
/* @implements 0x80257B04 tgr BrSfxVoiceStart */
void BrSfxVoiceStart(short v, const signed char *start, unsigned int len, unsigned int loop)
{
  D_80378F50[v].start = start;
  D_80378F50[v].len = len;
  D_80378F50[v].loop = loop;
  D_802A4920[v].vol = 0;
  D_802A4920[v].pos = start;
  D_802A4920[v].frac = 0;
  D_802A4920[v].baseVol = 0x200020;
  D_802A4920[v].rate = 0x100000000LL;
}

/* WHAT IT DOES: Start a sound voice on a sample: record the sample's
 * start, end and loop, point the voice at the start, silent, at the normal
 * rate (1.0 in 32.32). */
/* @implements 0x80257B78 tgr BrSfxVoicePlay */
void BrSfxVoicePlay(short v, const signed char *start, unsigned int end, unsigned int loop)
{
  D_80378F50[v].start = start;
  D_80378F50[v].len = end;
  D_80378F50[v].loop = loop;
  D_802A4920[v].baseVol = 0;
  D_802A4920[v].vol = 0;
  D_802A4920[v].pos = start;
  D_802A4920[v].frac = 0;
  D_802A4920[v].rate = 0x100000000ULL;
}

/* WHAT IT DOES: Set a sound voice's volume: two 16-bit channel levels,
 * a level over 32 is masked with 32 (bug preserved: the ROM ANDs, keeping
 * only that bit, rather than clamping). */
/* @implements 0x80257BE4 tgr BrSfxVoiceVolume */
void BrSfxVoiceVolume(short v, unsigned int vol)
{
  if ((vol & 0xffff) > 0x20) {
    vol &= 0xffff0020;
  }
  if ((vol >> 16) > 0x20) {
    vol &= 0x20ffff;
  }
  D_802A4920[v].baseVol = vol;
}

/* WHAT IT DOES: Keep the six sound-effect voices' samples looping, a
 * stereo pair at a time: a playing voice that has run past its sample's end
 * jumps back by the loop length, or stops if the sample does not loop. */
/* @implements 0x80257C44 tgr BrSfxLoopSamples */
void BrSfxLoopSamples(void)
{
  int i;

  for (i = 0; i < 6; i += 2) {
    if (D_802A4920[i].rate != 0 && D_802A4920[i].pos >= D_80378F50[i].start + D_80378F50[i].len) {
      if (D_80378F50[i].loop != 0) {
        D_802A4920[i].pos -= D_80378F50[i].loop;
      } else {
        D_802A4920[i].rate = 0;
      }
    }
    if (D_802A4920[i + 1].rate != 0 && D_802A4920[i + 1].pos >= D_80378F50[i + 1].start + D_80378F50[i + 1].len) {
      if (D_80378F50[i + 1].loop != 0) {
        D_802A4920[i + 1].pos -= D_80378F50[i + 1].loop;
      } else {
        D_802A4920[i + 1].rate = 0;
      }
    }
  }
}

/* WHAT IT DOES: The mixer thread, woken by the music timer: scale every
 * music voice's volume by the music level and fade, and every effect
 * voice's two channel volumes by the effects level and fade; keep the music
 * samples looping and step the module on alternate wake-ups; mix what has
 * played since the last wake-up (the music voices, then the effects), keep
 * the effects samples looping, then update rumble. */
/* @implements 0x80257D3C tgr BrMusicThread */
void BrMusicThread(void *arg)
{
  extern int D_802A4A0C;            /* 0x802A4A0C: the module steps on alternate wake-ups */
  extern int D_80379938;                 /* 0x80379938: voice counter */
  unsigned int lo;
  unsigned int hi;

  for (;;) {
    D_802A4A0C ^= 1;
    tgr_audio_wait();
    for (D_80379938 = 0; D_80379938 < D_802A49C0; D_80379938++) {
      D_802A4798[D_80379938].vol = (unsigned int)(D_802A4798[D_80379938].baseVol * D_802A49C4 * D_802A49C8) >> 16;
    }
    for (D_80379938 = 0; D_80379938 < 6; D_80379938++) {
      lo = D_802A4920[D_80379938].baseVol & 0xffff;
      hi = (unsigned int)D_802A4920[D_80379938].baseVol >> 16;
      lo = D_802A49CC * lo * D_802A49D0 >> 16;
      hi = D_802A49CC * hi * D_802A49D0 >> 16;
      D_802A4920[D_80379938].vol = (hi << 16) + lo;
    }
    BrMusicLoopSamples();
    if (D_802A4A0C != 0 && D_80378F98 != 0) {
      BrModTick();
    }
    BrMixBlock(D_802A4798, D_802A49C0, D_802A4920, D_802A49B0);
    BrSfxLoopSamples();
    BrRumbleUpdate(0);
  }
}
