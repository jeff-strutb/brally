/* pack_stub_front.c: stand-ins for the pack core's functions the front end and start-up call, so
 * this branch links.  Deleted at merge (the pack core defines these). */
#include <stdlib.h>
#include "pack.h"

int tgr_converting;

void *tgr_pack_alloc(size_t n)
{
    return calloc(1, n ? n : 1);
}

void tgr_pack_begin(uint32_t id)
{
    (void)id;
}

void tgr_pack_end(void *root)
{
    (void)root;
}

void *tgr_pack_root(uint32_t id)
{
    (void)id;
    return NULL;
}

void tgr_pack_reset(uint32_t id)
{
    (void)id;
}
