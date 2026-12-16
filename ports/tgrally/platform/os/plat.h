/* plat.h: the platform layer's internals (platform/os, gfx, audio).
 *
 * What the game asks of the machine (tgr_os.h) is done here on the host:
 * the game is a host thread, the clock is real time with a retrace every
 * 1/60 s, and a load, a frame to draw or a controller read is done when the
 * game asks.  The game's frames are drawn by platform/gfx, one frame or
 * present at a time. */
#ifndef TGR_PLAT_H
#define TGR_PLAT_H
#include <stddef.h>
#include <stdint.h>
#include "tgr_os.h"
#include "tgr_addr.h"

/* ---- the run ---------------------------------------------------------------- */
typedef struct TgrConfig {
    int  headless;          /* no window, no pacing */
    int  frames;            /* stop after this many retraces (0: never) */
    const char *script;     /* scripted pad input (see os/si.c) */
    const char *shot_dir;   /* save frames as PNGs here: */
    const char *shot_at;    /* ... at these retraces (a comma list; named shots, never periodic) */
} TgrConfig;
extern TgrConfig g_tgr;

/* the cartridge's data, from ROM 0x70AB0 to its end (the initialised data and
 * the assets the game streams in), taken from the builder's ROM: assembled
 * into the executable at build time (tools/assets.py, ROMDATA=embed), or
 * written beside the game by the release builder and read at start-up
 * (ROMDATA=file, os/romdata.c). No ROM at run time either way */
#define TGR_ROMDATA_BASE TGR_DATA_ROM               /* the region's .data on (gen/tgr_region.h) */
#define TGR_ROMDATA_SIZE (0x800000u - TGR_DATA_ROM)  /* an 8 MB cartridge, less its code */
extern const uint8_t *tgr_romdata, *tgr_romdata_end;
int tgr_romdata_load(void);                         /* 1 when the data is in place */
/* ROM bytes [off, off + n) into dst; what lies outside the data reads as zero */
void tgr_rom_read(uint32_t off, void *dst, uint32_t n);
void tgr_sin_init(void);                    /* libultra's sine table, from the data (os/io.c) */

void tgr_addr_init(void);                    /* the native tables' pages (os/addr.c) */
void tgr_lift(void);                        /* the cartridge's data into the objects (os/lift.c) */
/* the native memory the original address a names in the cartridge's data or
 * a fixed area: what the addresses in the cartridge's display lists mean */
void *tgr_data_ptr(uint32_t a);
void tgr_log(const char *fmt, ...);

/* ---- the run and the clock (os/thread.c) ------------------------------------ */
uint64_t tgr_count(void);                   /* the clock: 46.875 MHz ticks since the start */
uint32_t tgr_frame(void);                   /* retraces so far */
void tgr_os_start(void (*boot)(void));      /* run BrBoot on the game's thread */
void tgr_pak_init(void);                    /* in play, the Controller Pak file (os/si.c) */
void tgr_os_wait(void);                     /* the caller (the process) waits for the end */
int  tgr_os_finished(void);                 /* the run is over (--frames reached) */
void tgr_os_lock(void);                     /* the input, from the host's thread */
void tgr_os_unlock(void);

/* ---- the controllers (os/si.c) ---------------------------------------------- */
void tgr_input_frame(uint32_t frame);       /* the pads' state at this retrace */
int  tgr_pads(void);                        /* controllers plugged in */

/* ---- the RCP (gfx/) -------------------------------------------------------- */
void tgr_rcp_task(const void *dl);          /* draw it (gfx/rcp.c, onto render/rdr.h) */
void tgr_dump_state(const char *path, uint32_t dl);  /* game memory as the original holds it, to a file */
void tgr_gfx_swap(const void *fb);          /* the frame buffer the display shows */
void tgr_gfx_present(void);                 /* the retrace: show it */
void tgr_gfx_init(void);
void tgr_gfx_lock(void);                    /* the renderer: one task or present at a time */
void tgr_gfx_unlock(void);

/* ---- audio out (audio/out.c) ------------------------------------------------ */
void tgr_audio_init(void);
/* the output's low-pass cut, Hz (0: none past the resampler's own; audio/out.c) */
void tgr_audio_lowpass(int hz);
/* what the mixer made: stereo floats (-1..1), interleaved, at the rate it mixes at */
void tgr_audio_buffer(const float *lr, int frames, int rate);
#endif
