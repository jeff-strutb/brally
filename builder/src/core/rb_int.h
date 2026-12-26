/* rb_int.h: what the core's files share. */
#ifndef RB_INT_H
#define RB_INT_H

#include <stdio.h>
#include "rb.h"

#ifdef _WIN32
#define RB_SEP '\\'
#else
#define RB_SEP '/'
#endif

/* ---- files (util.c): UTF-8 paths on every system ---------------------------------- */
FILE    *rb_fopen(const char *path, const char *mode);
int      rb_seek(FILE *f, uint64_t off);              /* 1 on success */
uint64_t rb_file_size(const char *path);              /* 0 when missing */
int      rb_is_dir(const char *path);
int      rb_exists(const char *path);
int      rb_mkdirs(const char *path);                 /* mkdir -p; 1 on success */
int      rb_rmtree(const char *path);                 /* rm -rf; 1 on success */
/* fn for each file under a folder: its path, and its place in the folder; in the order of their names */
int      rb_walk(const char *dir, void (*fn)(void *ctx, const char *path, const char *rel), void *ctx);
int      rb_rename(const char *from, const char *to);
int      rb_write_file(const char *path, const void *p, size_t n);
int      rb_write_private(const char *path, const void *p, size_t n);  /* a new file only this user reads */
void    *rb_read_file(const char *path, size_t *n);   /* malloc'd; NULL when unreadable */
void     rb_join(char *out, size_t n, const char *a, const char *b);
void     rb_dirname(char *out, size_t n, const char *path);
int      rb_set_exec(const char *path);               /* chmod 755 (POSIX) */
int      rb_copy_file(const char *from, const char *to);
int      rb_copy_tree(const char *from, const char *to);   /* cp -R of a folder (POSIX) */
int      rb_random(void *p, size_t n);                /* from the system; 1 on success */
#define RB_BUILDER "Rally Builder"
void     rb_user_dir(char *out, size_t n);            /* the builder's own folder among the user's */
/* a program run to its end: exe with argv (NULL-ended, argv[0] the exe's name) in the folder cwd (NULL: ours),
 * `NAME=value` strings of env (NULL-ended, or NULL) added to its environment, what it printed (both streams;
 * the last n-1 bytes) in out; its exit status, -1 when it could not run or did not exit */
int      rb_run(const char *exe, const char *const argv[], const char *cwd, const char *const env[], char *out, size_t n);

/* ---- the disc (disc.c) --------------------------------------------------------------- */
typedef struct rb_track { int number, audio; uint32_t start, count; } rb_track;   /* sectors */
typedef struct rb_cue { char file[1024]; int ntracks; rb_track t[99]; } rb_cue;
int rb_cue_parse(const char *path, rb_cue *cue, uint64_t bin_size, char *err, size_t errlen);
/* the files of the data track the game reads into dir (disc.c KEEP_*) */
int rb_extract_data_track(const char *bin, const char *dir, rb_progress cb, void *ctx, double lo, double hi,
                          volatile int *cancel, char *err, size_t errlen);

/* ---- FLAC (flac.c) ------------------------------------------------------------------- */
/* frames of 16-bit stereo PCM at 44.1 kHz read from f (little-endian, as the
 * disc's audio sectors hold them) encoded to path */
int rb_flac_encode(FILE *f, uint64_t frames, const char *path, rb_progress cb, void *ctx, double lo, double hi,
                   volatile int *cancel, char *err, size_t errlen);

/* ---- icons (icon.c) ------------------------------------------------------------------ */
/* an .ico's largest image as an .icns (PNG entries, nearest-neighbour scaled) */
int rb_ico_to_icns(const char *ico, const char *icns, char *err, size_t errlen);
/* the same as one PNG, px a side (Linux: the window's and the launcher's icon) */
int rb_ico_to_png(const char *ico, const char *png, int px, char *err, size_t errlen);

/* ---- SHA-256 and ECDSA over P-256 (sign.c) ------------------------------------------- */
typedef struct rb_sha256 { uint32_t h[8]; uint64_t len; uint8_t buf[64]; } rb_sha256;
void rb_sha256_init(rb_sha256 *s);
void rb_sha256_update(rb_sha256 *s, const void *p, size_t n);
void rb_sha256_final(rb_sha256 *s, uint8_t out[32]);
/* the public point (x, y; 32 bytes each, big-endian) of a private key; 0: it is no key */
int  rb_p256_public(const uint8_t key[32], uint8_t pub[64]);
/* r and s for a hash, the nonce by RFC 6979; the result is checked before it is given; 0: failed */
int  rb_p256_sign(const uint8_t key[32], const uint8_t hash[32], uint8_t rs[64]);
int  rb_p256_verify(const uint8_t pub[64], const uint8_t hash[32], const uint8_t rs[64]);

/* ---- Android packages (apk.c) -------------------------------------------------------- */
typedef struct rb_asset { const char *name, *path; } rb_asset;    /* its whole name there ("assets/..."), the file */
/* the package at `from`, not signed, with files added to it as they are, signed with this player's
 * key (made when there is none), to `to` */
int  rb_apk_make(const char *from, const rb_asset *add, int nadd, const char *to, rb_progress cb, void *ctx, double lo,
                 double hi, volatile int *cancel, char *err, size_t errlen);
/* 1 when the package has a file of that name */
int  rb_apk_has(const char *path, const char *name);

void rb_err(char *err, size_t errlen, const char *fmt, ...);

#endif
