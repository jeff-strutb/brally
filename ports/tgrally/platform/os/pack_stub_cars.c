/* pack_stub_cars.c: stand-ins for the pack core's functions the car and model
 * converters call, so this branch links alone.  Deleted at merge. */
#include <stdlib.h>
#include "pack.h"

int tgr_converting;

void *tgr_pack_alloc(size_t n)
{
    return calloc(1, n ? n : 16);       /* (malloc's blocks are 16-byte aligned) */
}

void tgr_pack_begin(uint32_t id) { (void)id; }
void tgr_pack_end(void *root) { (void)root; }
void *tgr_pack_root(uint32_t id) { (void)id; return NULL; }
void tgr_pack_reset(uint32_t id) { (void)id; }
void *tgr_pack_clone(uint32_t id, void **mem) { (void)id; (void)mem; return NULL; }
void tgr_pack_clone_free(void *mem) { (void)mem; }
