/* pack_stub_tex.c: stand-ins for the pack's functions (os/pack.h) so this branch links
 * on its own.  Deleted at merge: the pack's own pack.c provides them. */
#include <stdlib.h>
#include <string.h>
#include "pack.h"

int tgr_converting;

void *tgr_pack_alloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    return p;
}
void tgr_pack_begin(uint32_t id) { (void)id; }
void tgr_pack_end(void *root) { (void)root; }
void *tgr_pack_root(uint32_t id) { (void)id; return NULL; }
void tgr_pack_reset(uint32_t id) { (void)id; }
void tgr_conv_startup(void) {}
void tgr_conv_tracks(void) {}
void tgr_conv_cars(void) {}
void tgr_conv_models(void) {}
void tgr_conv_front(void) {}
