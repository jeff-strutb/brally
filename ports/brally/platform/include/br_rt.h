/* br_rt.h: the C runtime extras the game called (the MSVC runtime's), as
 * the port's own (platform/common/crt.c). */
#ifndef BR_RT_H
#define BR_RT_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* The MSVC runtime's extras the game called, as the port's own: string case
 * and number formatting, and a directory listing by pattern
 * (platform/common/crt.c). */
/* a 16-byte identifier (the game's DirectX-era GUIDs, kept as data) */
typedef struct BrGuid { uint32_t Data1; uint16_t Data2, Data3; uint8_t Data4[8]; } BrGuid;

/* a file a listing found */
typedef struct BrDirEntry {
    int       is_dir;
    uint32_t  size;
    char      name[260];
} BrDirEntry;
int      br_dir_list(const char *pattern, BrDirEntry *out, int max);   /* how many matched, up to max */
char    *br_itoa(int v, char *out, int radix);
char    *br_ltoa(long v, char *out, int radix);
char    *br_strupr(char *s);
char    *br_strlwr(char *s);
int      br_stricmp(const char *a, const char *b);
int      br_strnicmp(const char *a, const char *b, size_t n);

#ifdef __cplusplus
}
#endif
#endif
