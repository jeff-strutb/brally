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
FILE    *rb_fopen(const char *path, const char *mode);    /* ("fd:N": an open file, Android) */
int      rb_seek(FILE *f, uint64_t off);              /* 1 on success */
uint64_t rb_file_size(const char *path);              /* 0 when missing */
int      rb_is_dir(const char *path);
int      rb_exists(const char *path);
int      rb_mkdirs(const char *path);                 /* mkdir -p; 1 on success */
int      rb_rmtree(const char *path);                 /* rm -rf; 1 on success */
/* fn for each file under a folder: its path, and its place in the folder; in the order of their names */
int      rb_walk(const char *dir, void (*fn)(void *ctx, const char *path, const char *rel), void *ctx);
int      rb_rename(const char *from, const char *to);
#define BRGLIDE_MD5 "5d6417cd547097fd00954c6874f85e97"   /* BRGlide.dll on the retail disc */
int      rb_write_file(const char *path, const void *p, size_t n);
void    *rb_read_file(const char *path, size_t *n);   /* malloc'd; NULL when unreadable */
void     rb_join(char *out, size_t n, const char *a, const char *b);
void     rb_dirname(char *out, size_t n, const char *path);
int      rb_copy_file(const char *from, const char *to);
void     rb_setenv(const char *name, const char *value);   /* for the programs started from here */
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

void rb_err(char *err, size_t errlen, const char *fmt, ...);

#endif
