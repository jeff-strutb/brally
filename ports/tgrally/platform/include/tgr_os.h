/* tgr_os.h: what the game asks of the machine (platform/os): the retrace and
 * the clock, the picture, the cartridge's data, the controllers, Controller
 * Pak and Rumble Pak, the cartridge's EEPROM, the drawing of a frame and the
 * audio out.
 *
 * Every core TU is compiled with this header forced in, so a TU's own
 * declaration of one of these that disagrees with it is an error.
 *
 * The objects the game allocates (the Controller Pak's handle, the pads'
 * state) live in game memory at their original addresses, so they keep the
 * layout they had on the N64: an address in them is a 4-byte original address
 * (TgrAddr). */
#ifndef TGR_OS_H
#define TGR_OS_H
#include <stdint.h>

typedef uint32_t TgrAddr;           /* an original address (tgr_addr.h) */

typedef struct {                    /* one controller's state, as the game keeps it */
    uint16_t button;
    int8_t   stick_x;
    int8_t   stick_y;
    uint8_t  errnum;
} TgrPad;

typedef struct {                    /* what is plugged into a controller port */
    uint16_t type;
    uint8_t  status;
    uint8_t  errnum;
} TgrPadStatus;

typedef struct {                    /* 0x68 bytes */
    int32_t status;
    TgrAddr reserved;
    int32_t channel;
    uint8_t id[32];
    uint8_t label[32];
    int32_t version;
    int32_t dir_size;
    int32_t inode_table;
    int32_t minode_table;
    int32_t dir_table;
    int32_t inode_start_page;
    uint8_t banks;
    uint8_t activebank;
    uint8_t pad66[2];
} TgrPak;

typedef struct {                    /* 0x20 bytes */
    uint32_t file_size;
    uint32_t game_code;
    uint16_t company_code;
    char     ext_name[4];
    char     game_name[16];
    char     pad1e[2];
} TgrPakFile;

typedef struct { uint8_t type; uint8_t pad[3]; uint32_t regs[19]; } TgrVideoMode;   /* 0x50 bytes */

#define TGR_PAK_NONE      1
#define TGR_PAK_INVALID     5
#define TGR_PAK_FULL       8
#define TGR_PAK_ID_FATAL    10

#ifdef __cplusplus
extern "C" {
#endif
/* the game's view of the machine */
extern int32_t  tgr_tv_type;
extern unsigned long long tgr_clock_rate;   /* the clock's ticks a second (the core's u64: uint64_t is unsigned long on Linux) */

/* the clock: ticks of tgr_clock_rate since the start, standing still while the window is in the background */
uint32_t tgr_clock(void);
/* the retrace: block until the display's next one (60 a second; 50 in Europe) */
void     tgr_retrace_wait(void);

/* the picture: the finished frame buffer, and the display's settings */
void     tgr_video_mode(TgrVideoMode *mode);
void     tgr_video_features(uint32_t func);
void     tgr_video_show(void *fb);

/* the cartridge's data: bytes [rom, rom + n) into dst (what lies outside reads as zero) */
void     tgr_rom_read(uint32_t rom, void *dst, uint32_t n);

/* a frame: the game's list of drawing commands (include/tgr/gbi.h), drawn */
void     tgr_gfx_task(const void *dl);

/* the controllers: what is plugged in, and the state of all four now */
int32_t  tgr_pad_init(uint8_t *bitpattern, TgrPadStatus *status);
void     tgr_pad_read(TgrPad *pad);

int32_t  tgr_pak_present(uint8_t *pattern);
int32_t  tgr_pak_open(TgrPak *pfs, int32_t channel);
int32_t  tgr_pak_open_new(TgrPak *pfs, int32_t channel);
int32_t  tgr_pak_repair(TgrPak *pfs);
int32_t  tgr_pak_check(TgrPak *pfs);
int32_t  tgr_pak_find(TgrPak *pfs, uint16_t company, uint32_t game, uint8_t *name, uint8_t *ext,
                       int32_t *file_no);
int32_t  tgr_pak_create(TgrPak *pfs, uint16_t company, uint32_t game, uint8_t *name, uint8_t *ext,
                           int32_t length, int32_t *file_no);
int32_t  tgr_pak_delete(TgrPak *pfs, uint16_t company, uint32_t game, uint8_t *name, uint8_t *ext);
int32_t  tgr_pak_io(TgrPak *pfs, int32_t file_no, uint8_t flag, int32_t offset, int32_t size,
                            uint8_t *data);
int32_t  tgr_pak_free(TgrPak *pfs, int32_t *bytes);
int32_t  tgr_pak_count(TgrPak *pfs, int32_t *max_files, int32_t *files_used);
int32_t  tgr_pak_stat(TgrPak *pfs, int32_t file_no, TgrPakFile *state);
int32_t  tgr_rumble_open(TgrPak *pfs, int32_t channel);
int32_t  tgr_rumble_on(TgrPak *pfs);
int32_t  tgr_rumble_off(TgrPak *pfs);
/* the cartridge's EEPROM (Europe and Japan: 4 Kbit, 64 blocks of 8 bytes) */
int32_t  tgr_eeprom_probe(void);                     /* 1: a 4 Kbit part */
int32_t  tgr_eeprom_long_read(uint8_t address, uint8_t *buffer, int32_t length);
int32_t  tgr_eeprom_long_write(uint8_t address, uint8_t *buffer, int32_t length);

/* the mixer's own thread, woken every tick of the clock */
void     tgr_audio_tick(uint32_t usec);              /* the mixer's period, counted from now */
void     tgr_audio_start(void (*mixer)(void *arg));  /* run it on a host thread of its own */
void     tgr_audio_wait(void);                       /* its next tick (the mixer may run two behind) */

void     tgr_print(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* the libm member the game links (gu's sinf/cosf are core C) */
int16_t  sins(uint16_t angle);
int16_t  coss(uint16_t angle);
#ifdef __cplusplus
}
#endif
#endif
