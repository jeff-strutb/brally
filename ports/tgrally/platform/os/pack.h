/* pack.h: the cartridge's data converted once, by the builder (tgr --convert), into a native pack */
#ifndef TGR_PACK_H
#define TGR_PACK_H
#include <stddef.h>
#include <stdint.h>
#define TGR_PK(kind, n) (((uint32_t)(kind) << 24) | ((uint32_t)(n) & 0xFFFFFFu))
enum { TGR_PK_TRACK = 1, TGR_PK_CAR = 2, TGR_PK_MODEL = 3, TGR_PK_FRONT = 4, TGR_PK_STARTUP = 5 };
extern int tgr_converting;                 /* 1 while tgr --convert runs; 0 in play */
void *tgr_pack_alloc(size_t n);            /* convert: from the pack's arena, 16-byte aligned, zeroed */
void  tgr_pack_begin(uint32_t id);         /* convert: what is allocated from here to tgr_pack_end is file id's */
void  tgr_pack_end(void *root);            /* convert: ... and root is the structure the game installs */
void *tgr_pack_root(uint32_t id);          /* play: file id's root, NULL if the pack has none */
void  tgr_pack_reset(uint32_t id);         /* play: file id's bytes back as converted, for data the game changes */
void *tgr_pack_clone(uint32_t id, void **mem);   /* play: a private copy of file id's bytes as converted, its pointers into itself moved with it; *mem holds the copy (reused, grown or freed by the caller via tgr_pack_clone_free); returns the copy's root */
void  tgr_pack_clone_free(void *mem);
void  tgr_conv_startup(void);              /* convert: each subsystem converts all of its files */
void  tgr_conv_tracks(void);
void  tgr_conv_cars(void);
void  tgr_conv_models(void);
void  tgr_conv_front(void);
void  tgr_conv_sounds(void);              /* (the car sounds: src/audio/sfxconv.c) */
#endif
