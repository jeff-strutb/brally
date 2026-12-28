/* packrt.h: the pack's own machinery (os/pack.c, os/packos.c, os/main.c); the
 * API the loaders use is pack.h.
 *
 * The cartridge's data is converted once, when the game is built (the builder
 * runs the game with --convert): pack.c runs the loaders' conv functions into
 * an arena, then writes the pack, which holds the game's objects' bytes, the
 * arena, an index of the files converted, and the pointers in them as
 * relocations.  A pointer is found without knowing any layout: the converter
 * runs a second time as a process of its own (--convert-pass2), the arena
 * at another address and the heap moved, and every aligned word of the objects
 * and the arena is classified in each run as a pointer into the arena, an
 * object or a function, or plain data; the two packs must be the same
 * byte for byte, and a word that differs and is not the same pointer in both
 * is an error.  A phone's app cannot start another process: there the pointers
 * are known beforehand, a list of where they are taken from the pack the two
 * runs made when the release was built (release/sites.py), and one run does.  In play, pack_load copies the objects and the arena in and
 * makes the pointers again. */
#ifndef TGR_PACKRT_H
#define TGR_PACKRT_H
#include <stddef.h>
#include <stdint.h>

/* the pack's file, and the library it belongs to (Remastered carries two:
 * ports/remastered/platform/rm_tgrp.h names the second's) */
#ifndef TGR_PACK_NAME
#define TGR_PACK_NAME "tgrdata.bin"         /* beside the game (host_resource_dir) */
#define TGR_PACK_ENV  "TGR_DATA"            /* names another file */
#define TGR_SITES_ENV "TGR_SITES"           /* convert in one run, with the list of pointers this file holds */
#define TGR_PACK_LIB  "tgr"                 /* the library a second run is told to be (TGR_CONVERT_LIB) */
#endif

/* convert: tgr --convert OUT (OUT a file, or a folder the pack is made in),
 * and the second run --convert-pass2 TMP; 0 when done */
int tgr_convert(const char *out, int pass2);
/* play: the pack in place (its objects and arena); 1 when it is */
int tgr_pack_load(void);
/* the pack as an array in the program (a build that carries it in itself) */
void tgr_pack_embed(const void *p, size_t n);
/* convert: each loader's tables in the pack, the sine table among them (os/io.c) */
void tgr_conv_sin(void);

/* the operating system's side (os/packos.c, compiled with the system's headers) */
void *pkos_reserve(size_t n, uintptr_t hint);       /* n bytes of address space, zeroed, committed by pkos_commit; NULL */
void  pkos_release(void *base, size_t n);
int   pkos_commit(void *base, size_t from, size_t to);
int   pkos_exe_path(char *path, size_t n);          /* this program's file; 0 when unknown */
int   pkos_is_dir(const char *path);
void  pkos_setenv(const char *name, const char *value);
intptr_t pkos_spawn(const char *exe, const char *const *argv);   /* a process running (0: could not start) */
int   pkos_wait(intptr_t proc);                     /* its exit status (-1: it did not exit) */
#endif
