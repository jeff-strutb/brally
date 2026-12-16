/* addr.c: the game's 32-bit addresses (tgr_addr.h) and the memory they name.
 *
 * Each data symbol of the game is a native object (tgr_objs, tgr_natives),
 * and so is each stretch of the cartridge's data between them (tgr_gaps);
 * the arena, tgr_rdram, holds what no object owns: the fixed buffers the
 * game keeps at addresses of its own.  An address the game keeps is looked
 * up here: in an object, it is that object's byte; elsewhere in the
 * arena's range, the arena's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tgr_addr.h"
#include "tgr_syms.h"

/* the N64's RAM, tgr_rdram, is defined in build/tgrally/null-null/gen/arena.s */

typedef struct {
    uint32_t addr, span;        /* original address, bytes there */
    uint8_t *nat;
    uint32_t size;              /* bytes natively */
    int      ptrs;              /* a table of pointers: 4 bytes there, 8 here */
} Ent;
static Ent *s_ent;              /* by original address */
static int s_nent;
static uint16_t s_page[(TGR_RDRAM_SIZE >> 12) + 1];     /* first entry ending after the page's start */
static const Ent **s_bynat;     /* by native address */

/* ---- windows: native memory outside the arena the game stores an address of */
#define WIN_FIRST 0x20
#define WIN_LAST  0x7F
#define WIN_SPAN  0x1000000u
static uintptr_t s_win[WIN_LAST + 1];

static int cmp_addr(const void *a, const void *b)
{
    uint32_t x = ((const Ent *)a)->addr, y = ((const Ent *)b)->addr;
    return x < y ? -1 : x > y;
}

static int cmp_nat(const void *a, const void *b)
{
    uintptr_t x = (uintptr_t)(*(const Ent *const *)a)->nat, y = (uintptr_t)(*(const Ent *const *)b)->nat;
    return x < y ? -1 : x > y;
}

static const Ent *ent_at(uint32_t k)        /* k: 0x80XXXXXX */
{
    int i = s_page[(k & (TGR_RDRAM_SIZE - 1)) >> 12];
    while (i < s_nent && s_ent[i].addr + s_ent[i].span <= k)
        i++;
    return i < s_nent && s_ent[i].addr <= k ? &s_ent[i] : NULL;
}

static const Ent *ent_of(const void *p)
{
    uintptr_t a = (uintptr_t)p;
    int lo = 0, hi = s_nent;
    while (lo < hi) {                       /* the last object starting at or before p */
        int m = (lo + hi) / 2;
        if ((uintptr_t)s_bynat[m]->nat <= a)
            lo = m + 1;
        else
            hi = m;
    }
    if (lo > 0) {
        const Ent *e = s_bynat[lo - 1];
        if (a - (uintptr_t)e->nat < e->size)
            return e;
    }
    return NULL;
}

uint32_t tgr_addr32_slow(const void *p)
{
    uintptr_t a = (uintptr_t)p, base = a & ~(uintptr_t)(WIN_SPAN - 1);
    const Ent *e;
    int i;
    if (p == NULL)
        return 0;
    if ((e = ent_of(p)) != NULL) {
        uint32_t d = (uint32_t)(a - (uintptr_t)e->nat);
        if (!e->ptrs)
            return e->addr + d;
        if (d % sizeof(void *) == 0)         /* element k of a table is 4 bytes on, not 8 */
            return e->addr + d / (uint32_t)sizeof(void *) * 4;
    }
    for (i = WIN_FIRST; i <= WIN_LAST; i++) {
        if (s_win[i] == base)
            return (uint32_t)i << 24 | (uint32_t)(a - base);
        if (s_win[i] == 0) {
            s_win[i] = base;
            return (uint32_t)i << 24 | (uint32_t)(a - base);
        }
    }
    fprintf(stderr, "tgr: out of address windows for %p\n", p);
    abort();
}

uint8_t tgr_natpage[TGR_RDRAM_SIZE >> 12];

/* the objects' addresses: which pages of the arena's range they take, and
 * the lookup by address */
void tgr_addr_init(void)
{
    int i, n = 0;
    uint32_t pg;
    s_ent = malloc((size_t)(tgr_nobjs + tgr_nnatives + tgr_ngaps + 1) * sizeof *s_ent);
    s_bynat = malloc((size_t)(tgr_nobjs + tgr_nnatives + tgr_ngaps + 1) * sizeof *s_bynat);
    for (i = 0; i < tgr_nobjs; i++) {
        const TgrObj *o = &tgr_objs[i];
        Ent e = {o->addr, o->span, (uint8_t *)o->nat, o->size, 0};
        s_ent[n++] = e;
    }
    for (i = 0; i < tgr_nnatives; i++) {
        const TgrNat *t = &tgr_natives[i];
        Ent e = {t->addr, 4 * t->count, (uint8_t *)t->nat, (uint32_t)(sizeof(void *) * t->count), 1};
        s_ent[n++] = e;
    }
    for (i = 0; i < tgr_ngaps; i++) {            /* the data no symbol names */
        const TgrGap *g = &tgr_gaps[i];
        Ent e = {g->addr, g->size, g->nat, g->size, 0};
        s_ent[n++] = e;
    }
    s_nent = n;
    qsort(s_ent, (size_t)n, sizeof *s_ent, cmp_addr);
    for (i = 0; i < n; i++)
        s_bynat[i] = &s_ent[i];
    qsort(s_bynat, (size_t)n, sizeof *s_bynat, cmp_nat);
    for (i = 0, pg = 0; pg <= (TGR_RDRAM_SIZE >> 12); pg++) {
        uint32_t k = 0x80000000u + (pg << 12);
        while (i < n && s_ent[i].addr + s_ent[i].span <= k)
            i++;
        s_page[pg] = (uint16_t)i;
    }
    for (i = 0; i < n; i++) {
        uint32_t lo = s_ent[i].addr & (TGR_RDRAM_SIZE - 1);
        uint32_t hi = lo + s_ent[i].span - 1;
        for (pg = lo >> 12; pg <= hi >> 12; pg++)
            tgr_natpage[pg] = 1;
    }
}

void *tgr_ptr32_slow(uint32_t a)
{
    uint32_t w = a >> 24;
    if (a == 0)
        return NULL;
    if (((a & 0xDFFFFFFFu) - 0x80000000u) < TGR_RDRAM_SIZE) {
        uint32_t k = (a & 0xDFFFFFFFu) | 0x80000000u;
        const Ent *e = ent_at(k);
        if (e) {
            uint32_t d = k - e->addr;
            if (!e->ptrs)
                return e->nat + d;
            if (d % 4 == 0)
                return e->nat + d / 4 * sizeof(void *);
        }
        return tgr_rdram + (a & (TGR_RDRAM_SIZE - 1));
    }
    if (w >= WIN_FIRST && w <= WIN_LAST && s_win[w])
        return (void *)(s_win[w] + (a & (WIN_SPAN - 1)));
    if (a < TGR_RDRAM_SIZE)                 /* a physical address */
        return tgr_rdram + a;
    fprintf(stderr, "tgr: no memory at %08X\n", a);
    return tgr_rdram;                       /* reads zeros rather than faulting */
}

/* ---- game functions by original address */
static int fn_cmp_va(const void *k, const void *e)
{
    uint32_t a = *(const uint32_t *)k, b = ((const TgrFn *)e)->va;
    return a < b ? -1 : a > b;
}

void *tgr_fn(uint32_t a)
{
    const TgrFn *f;
    if (a == 0)
        return NULL;
    f = bsearch(&a, tgr_fns, tgr_nfns, sizeof *tgr_fns, fn_cmp_va);
    if (!f) {
        if ((a >> 24) >= WIN_FIRST && (a >> 24) <= WIN_LAST)
            return tgr_ptr32_slow(a);       /* a native function the game was given */
        fprintf(stderr, "tgr: no function at %08X\n", a);
        abort();
    }
    return f->fn;
}

uint32_t tgr_fnaddr(const void *fn)
{
    int i;
    if (fn == NULL)
        return 0;
    for (i = 0; i < tgr_nfns; i++)
        if (tgr_fns[i].fn == fn)
            return tgr_fns[i].va;
    return tgr_addr32_slow(fn);
}
