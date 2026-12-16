/* pack_stub_tracks.c: stand-ins for the pack core (pack.c) so this branch links.
 * Deleted at merge. */
#include <stdlib.h>
#include <string.h>
#include "pack.h"

int tgr_converting;

void *tgr_pack_alloc(size_t n)
{
    void *p = aligned_alloc(16, (n + 15) & ~(size_t)15);
    if (p)
        memset(p, 0, n);
    return p;
}
void tgr_pack_begin(uint32_t id) { (void)id; }
void tgr_pack_end(void *root) { (void)root; }
void *tgr_pack_root(uint32_t id) { (void)id; return NULL; }
void tgr_pack_reset(uint32_t id) { (void)id; }
