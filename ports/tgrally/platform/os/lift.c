/* lift.c: the game's initialised data, from the cartridge's (tgr_romdata).
 *
 * What the N64's boot code did: the ROM's .data/.rodata (on the USA
 * cartridge ROM 0x70AB0..0xAD400) lands at 0x8026FAB0 and .bss after it is
 * zero; each region's bounds are in gen/tgr_region.h.  Here each symbol of
 * the game is a native object (tools/globals.py), and so is every stretch
 * of the data between the symbols (the cartridge's strings and tables that
 * have no name: tgr_gaps).  The cartridge's bytes are copied into them and
 * each multi-byte unit turned to the host's byte order by the layouts
 * globals.py reads from the source (its runs); an object the host lays out
 * differently (a pointer is 8 bytes) is built unit by unit.  Every
 * address the data holds in a pointer, in a variable or table or in a
 * field, becomes the native pointer to what it names, or the native
 * function when it is a code address: those that point into a gap lift
 * what they point at with the pointee's layout (into the pack's arena).
 * Only the conversion runs this (tgr --convert, os/pack.c): the pack it
 * writes holds the objects as they are left, and the game in play copies
 * them in. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tgr_syms.h"
#include "plat.h"
#include "pack.h"

#define DATA_VA   TGR_DATA_VA          /* the region's image (gen/tgr_region.h) */
#define DATA_ROM  TGR_DATA_ROM
#define DATA_END  TGR_DATA_END
#define TEXT_LO   TGR_TEXT_LO
#define DATA_LEN  (DATA_END - DATA_ROM)

static const uint8_t *s_data;          /* the cartridge's .data/.rodata, at DATA_VA */

static void swap_unit(uint8_t *p, uint32_t size)
{
    uint8_t t;
    switch (size) {
    case 2: t = p[0]; p[0] = p[1]; p[1] = t; break;
    case 4: t = p[0]; p[0] = p[3]; p[3] = t; t = p[1]; p[1] = p[2]; p[2] = t; break;
    case 8: {
        int i;
        for (i = 0; i < 4; i++) { t = p[i]; p[i] = p[7 - i]; p[7 - i] = t; }
        break;
    }
    }
}

/* ---- the cartridge's address space, as native memory ---------------------------- */
typedef struct Ent {                    /* original addresses [addr, addr + span) */
    uint32_t addr, span;
    uint8_t *nat;
    const TgrObj *o;                    /* a named object ... */
    const TgrNat *t;                    /* ... a pointer table (4 bytes there, 8 here) ... */
    uint32_t end;                       /* ... else a gap; the latest end of this entry and those before it */
} Ent;
static Ent *s_ent;
static int s_nent;

typedef struct Typed {                  /* data the host lays out differently, built apart from its gap */
    uint32_t addr, size;
    uint8_t *nat;
} Typed;
static Typed *s_typed;
static int s_ntyped;

static int ent_cmp(const void *a, const void *b)
{
    uint32_t x = ((const Ent *)a)->addr, y = ((const Ent *)b)->addr;
    return x < y ? -1 : x > y;
}

static void ent_build(void)
{
    int i, n = 0;
    uint32_t end = 0;
    free(s_ent);
    s_ent = (Ent *)calloc((size_t)(tgr_nobjs + tgr_nnatives + tgr_ngaps + 1), sizeof *s_ent);
    for (i = 0; i < tgr_nobjs; i++) {
        const TgrObj *o = &tgr_objs[i];
        Ent e = {o->addr, o->span, (uint8_t *)o->nat, o, NULL, 0};
        s_ent[n++] = e;
    }
    for (i = 0; i < tgr_nnatives; i++) {
        const TgrNat *t = &tgr_natives[i];
        Ent e = {t->addr, 4 * t->count, (uint8_t *)t->nat, NULL, t, 0};
        s_ent[n++] = e;
    }
    for (i = 0; i < tgr_ngaps; i++) {
        const TgrGap *g = &tgr_gaps[i];
        Ent e = {g->addr, g->size, g->nat, NULL, NULL, 0};
        s_ent[n++] = e;
    }
    s_nent = n;
    qsort(s_ent, (size_t)n, sizeof *s_ent, ent_cmp);
    for (i = 0; i < n; i++) {
        if (s_ent[i].addr + s_ent[i].span > end)
            end = s_ent[i].addr + s_ent[i].span;
        s_ent[i].end = end;
    }
}

static const Ent *ent_find(uint32_t a)
{
    int lo = 0, hi = s_nent, i;
    while (lo < hi) {                   /* past the last entry starting at or before a */
        int m = (lo + hi) / 2;
        if (s_ent[m].addr <= a)
            lo = m + 1;
        else
            hi = m;
    }
    for (i = lo - 1; i >= 0 && s_ent[i].end > a; i--)      /* (spans overlap: a name inside another) */
        if (a - s_ent[i].addr < s_ent[i].span)
            return &s_ent[i];
    return NULL;
}

/* the native offset of byte d of a shifted object, by its runs */
static int run_off(uint32_t run0, uint32_t nruns, uint32_t d, uint32_t *out)
{
    uint32_t j;
    for (j = 0; j < nruns; j++) {
        const TgrRun *r = &tgr_runs[run0 + j];
        uint32_t z = r->size ? r->size : 4, k;
        if (d < r->off)
            continue;
        k = r->stride ? (d - r->off) / r->stride : 0;
        if (k < r->count && d - r->off - k * r->stride < z) {
            *out = r->aoff + k * r->astride + (d - r->off - k * r->stride);
            return 1;
        }
    }
    return 0;
}

static const TgrFn *fn_at(uint32_t a)
{
    int lo = 0, hi = tgr_nfns;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (tgr_fns[m].va < a)
            lo = m + 1;
        else
            hi = m;
    }
    return lo < tgr_nfns && tgr_fns[lo].va == a ? &tgr_fns[lo] : NULL;
}

/* ---- lifting ----------------------------------------------------------------------- */
/* bytes of .data already turned native: each unit is lifted once, however many
 * pointers name it */
static uint8_t s_done[DATA_LEN];

static uint32_t be32_at(uint32_t a)
{
    const uint8_t *b = s_data + (a - DATA_VA);
    return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
}

static int in_data(uint32_t a, uint32_t n)
{
    return a >= DATA_VA && a - DATA_VA + n <= DATA_LEN;
}

static void swap_runs(uint32_t addr, uint8_t *base, uint32_t run0, uint32_t nruns)
{
    uint32_t j, k, b;
    for (j = 0; j < nruns; j++) {
        const TgrRun *r = &tgr_runs[run0 + j];
        if (!r->size)
            continue;
        for (k = 0; k < r->count; k++) {
            uint32_t a = addr + r->off + k * r->stride;
            int free = in_data(a, r->size);
            for (b = 0; free && b < r->size; b++)
                free = !s_done[a - DATA_VA + b];
            if (!free)
                continue;
            swap_unit(base + r->aoff + k * r->astride, r->size);
            memset(s_done + (a - DATA_VA), 1, r->size);
        }
    }
}

static void *resolve(uint32_t a, uint32_t pt);
void tgr_be_to_native(void *p, uint32_t size);

/* a shifted object's units, each from the cartridge's bytes at addr to where the host has it */
static void lift_runs(uint32_t addr, uint8_t *base, uint32_t run0, uint32_t nruns)
{
    uint32_t j, k;
    for (j = 0; j < nruns; j++) {
        const TgrRun *r = &tgr_runs[run0 + j];
        uint32_t z = r->size ? r->size : 4;
        for (k = 0; k < r->count; k++) {
            uint32_t a = addr + r->off + k * r->stride;
            uint8_t *p = base + r->aoff + k * r->astride;
            const uint8_t *b;
            if (!in_data(a, z))
                continue;
            b = s_data + (a - DATA_VA);
            if (r->size == 0) {
                void *v = resolve(be32_at(a), r->pt);
                memcpy(p, &v, sizeof v);
            } else if (r->size == 1) {
                *p = *b;
            } else {
                memcpy(p, b, r->size);
                swap_unit(p, r->size);
            }
            if (r->size != 1)
                memset(s_done + (a - DATA_VA), 1, z);
        }
    }
}

/* the native memory the original address a is, or NULL; *ent the entry it is in */
static void *locate(uint32_t a, const Ent **ent)
{
    const Ent *e;
    uint32_t d, o;
    int i;
    for (i = 0; i < s_ntyped; i++)
        if (a - s_typed[i].addr < s_typed[i].size) {
            *ent = NULL;
            return s_typed[i].nat + (a - s_typed[i].addr);
        }
    *ent = e = ent_find(a);
    if (!e)
        return NULL;
    d = a - e->addr;
    if (e->t)
        return d % 4 == 0 ? (void *)(e->nat + d / 4 * sizeof(void *)) : NULL;
    if (e->o && e->o->shifted)
        return run_off(e->o->run0, e->o->nruns, d, &o) ? (void *)(e->nat + o) : (void *)(e->nat + d);
    return e->nat + d;
}

/* data the host lays out differently, at a: built once, apart from the gap it lies in */
static void *typed_at(uint32_t a, const TgrPt *p, uint32_t pt)
{
    int i;
    Typed t;
    for (i = 0; i < s_ntyped; i++)
        if (s_typed[i].addr == a)
            return s_typed[i].nat;
    if (!in_data(a, p->size))
        return NULL;
    t.addr = a;
    t.size = p->size;
    t.nat = (uint8_t *)tgr_pack_alloc(p->asize);   /* (in the pack's arena: the objects point into it) */
    s_typed = (Typed *)realloc(s_typed, (size_t)(s_ntyped + 1) * sizeof *s_typed);
    s_typed[s_ntyped++] = t;                 /* (before its pointers: they may lead back to it) */
    lift_runs(a, t.nat, p->run0, p->nruns);
    return t.nat;
}

/* An original address the data holds, as the native pointer: a code
 * address the function, a number (not an address) itself, an address in
 * the data the memory it names; pt, what is there, lifts it with its layout. */
static void *resolve(uint32_t a, uint32_t pt)
{
    const Ent *e;
    void *p;
    const TgrPt *t = pt ? &tgr_pts[pt] : NULL;
    if (a == 0)
        return NULL;
    if (!(a & 0x80000000u))
        return (void *)(uintptr_t)a;        /* a number the source types as a pointer */
    if (a >= TEXT_LO && a < DATA_VA) {
        const TgrFn *f = fn_at(a);
        if (!f)
            fprintf(stderr, "tgr: data points at %08X, no function of the port\n", a);
        return f ? f->fn : NULL;
    }
    if (t && t->shifted && (!(e = ent_find(a)) || (!e->o && !e->t && e->nat)) && in_data(a, 1))
        return typed_at(a, t, pt);          /* what the data between the symbols holds that the host lays out differently */
    p = locate(a, &e);
    if (!p) {
        fprintf(stderr, "tgr: data points at %08X, which no object holds\n", a);
        return NULL;
    }
    if (t && !t->shifted && t->nruns && in_data(a, t->size) && e && !(e->o && e->o->shifted) && !e->t)
        swap_runs(a, (uint8_t *)p, t->run0, t->nruns);
    return p;
}

/* The native memory the original address a names in the cartridge's data
 * or fixed areas (what a display list's words hold), or NULL */
void *tgr_data_ptr(uint32_t a)
{
    const Ent *e;
    return a ? locate(a, &e) : NULL;
}

/* the cartridge's word at original address a of its data (0 outside it) */
uint32_t tgr_data_word(uint32_t a)
{
    return s_data && in_data(a, 4) ? be32_at(a) : 0;
}

/* n bytes in the cartridge's order (be) for original address a, stored where the host has
 * them: each unit of the object there turned native, a pointer made the native one (the
 * object's runs; a unit only partly in [a, a + n) is left).  Answers the native memory the
 * bytes span, *len its length, or NULL when no object holds a (be NULL: the span only). */
void *tgr_data_store(uint32_t a, const uint8_t *be, uint32_t n, uint32_t *len)
{
    const Ent *e;
    uint8_t *p = (uint8_t *)locate(a, &e);
    uint32_t d, lo = ~0u, hi = 0, j, k;
    *len = 0;
    if (!p)
        return NULL;
    if (!e || !e->o || !e->o->shifted) {          /* laid out as the cartridge has it */
        if (be) {
            memcpy(p, be, n);
            tgr_be_to_native(p, n);
        }
        *len = n;
        return p;
    }
    d = a - e->addr;
    for (j = 0; j < e->o->nruns; j++) {
        const TgrRun *r = &tgr_runs[e->o->run0 + j];
        uint32_t z = r->size ? r->size : 4, nz = r->size ? r->size : (uint32_t)sizeof(void *);
        for (k = 0; k < r->count; k++) {
            uint32_t o = r->off + k * r->stride;
            uint8_t *u = e->nat + r->aoff + k * r->astride;
            const uint8_t *b = be ? be + (o - d) : NULL;
            if (o < d || o + z > d + n)
                continue;
            if (!b)
                ;
            else if (r->size == 0) {
                void *v = resolve((uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3], r->pt);
                memcpy(u, &v, sizeof v);
            } else {
                memcpy(u, b, z);
                swap_unit(u, z);
            }
            if ((uint32_t)(u - e->nat) < lo)
                lo = (uint32_t)(u - e->nat);
            if ((uint32_t)(u - e->nat) + nz > hi)
                hi = (uint32_t)(u - e->nat) + nz;
        }
    }
    if (lo >= hi)
        return NULL;
    *len = hi - lo;
    return e->nat + lo;
}

void tgr_lift(void)
{
    int i;
    uint32_t k;
    s_data = tgr_romdata + (DATA_ROM - TGR_ROMDATA_BASE);   /* ROM DATA_ROM on */
    memset(s_done, 0, sizeof s_done);
    ent_build();
    /* the bytes first: each object's, and each gap's, as the cartridge has them */
    for (i = 0; i < tgr_nobjs; i++) {
        const TgrObj *o = &tgr_objs[i];
        uint32_t n = o->span < o->size ? o->span : o->size;
        if (!o->data || o->shifted)
            continue;
        if (!in_data(o->addr, n))
            n = o->addr < DATA_VA || o->addr - DATA_VA >= DATA_LEN ? 0 : DATA_LEN - (o->addr - DATA_VA);
        memcpy(o->nat, s_data + (o->addr - DATA_VA), n);
    }
    for (i = 0; i < tgr_ngaps; i++) {
        const TgrGap *g = &tgr_gaps[i];
        if (g->data && in_data(g->addr, g->size))
            memcpy(g->nat, s_data + (g->addr - DATA_VA), g->size);
    }
    /* then each unit turned native, and each pointer made one */
    for (i = 0; i < tgr_nobjs; i++) {
        const TgrObj *o = &tgr_objs[i];
        if (!o->data)
            continue;
        if (o->shifted)
            lift_runs(o->addr, (uint8_t *)o->nat, o->run0, o->nruns);
        else
            swap_runs(o->addr, (uint8_t *)o->nat, o->run0, o->nruns);
    }
    for (i = 0; i < tgr_nnatives; i++) {
        const TgrNat *n = &tgr_natives[i];
        if (!n->lifted)
            continue;
        for (k = 0; k < n->count; k++)
            n->nat[k] = resolve(be32_at(n->addr + 4 * k), n->pt);
    }
}

/* The bytes [p, p + size) of game memory, just written as the cartridge
 * has them (big-endian), turned native: every unit of a .data or .bss
 * symbol's layout lying wholly inside the range is swapped, and every
 * aligned word of a word-aligned range that no unit covers (a field the
 * port's layout leaves as padding: the game's records are words there).
 * (Europe's and Japan's intro demo copies game variables back out of its
 * recording.) */
void tgr_be_to_native(void *p, uint32_t size)
{
    static uint8_t done[0x10000];
    uint8_t *lo = (uint8_t *)p, *hi;
    uint32_t w, j, k, b;
    int i;
    if (size > sizeof done)
        size = sizeof done;
    hi = lo + size;
    memset(done, 0, size);
    for (i = 0; i < tgr_nobjs; i++) {
        const TgrObj *o = &tgr_objs[i];
        uint8_t *n = (uint8_t *)o->nat;
        if (n >= hi || n + o->size <= lo)
            continue;
        for (j = 0; j < o->nruns; j++) {
            const TgrRun *r = &tgr_runs[o->run0 + j];
            if (r->size < 2)
                continue;
            for (k = 0; k < r->count; k++) {
                uint8_t *u = n + r->aoff + k * r->astride;
                if (u >= lo && u + r->size <= hi) {
                    swap_unit(u, r->size);
                    for (b = 0; b < r->size; b++)
                        done[u - lo + b] = 1;
                }
            }
        }
    }
    if (size >= 4 && !((uintptr_t)lo & 3))
        for (w = 0; w + 4 <= size; w += 4)
            if (!done[w] && !done[w + 1] && !done[w + 2] && !done[w + 3])
                swap_unit(lo + w, 4);
}
