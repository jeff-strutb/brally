/* pack.c: the cartridge's data, converted once into a native pack (pack.h, packrt.h).
 *
 * Convert (tgr --convert OUT, run by the builder when it builds the game):
 * the cartridge's raw data is read, tgr_lift fills the game's objects from it
 * and each loader's conv function builds its files' native structures in the
 * arena (tgr_pack_alloc).  The pack written is
 *
 *   header (64 bytes: the hash of the object and function tables, the counts)
 *   regions   one entry for each object, pointer table and gap of the game, in the
 *             order of tgr_syms.c: its size and whether its bytes are stored
 *             (a region wholly inside another is not, a region of zeros is not)
 *   files     id, the arena range it was converted into, its root
 *   bytes     of the regions stored, in order
 *   arena     the converted structures
 *   relocs    16 bytes each: the word's place (a region or the arena, and its
 *             offset) and what it points at (the arena, a region, or a
 *             function of the game: tgr_fns)
 *
 * with every pointer's word zero.  The pointers are found without knowing
 * any layout: each aligned word of the regions and of the arena that holds an
 * address into the arena, into a region or of a function of the game is a
 * candidate, and the converter runs twice, the second time as a process of its
 * own (--convert-pass2) with the arena at another place and the heap moved.
 * A word is a pointer when both runs find it so and at the same place in
 * the same thing (an integer that happens to lie in one run's arena is a
 * candidate in that run alone, and holds the same in both); with the
 * pointers' words zeroed the two runs' bytes must be the same, and any
 * word that differs, a pointer to something that is none of those (the heap,
 * the cartridge's data, a string) or a value that changes, is reported with
 * where it is and the conversion fails.
 *
 * With TGR_SITES (a phone's app, which cannot start a process) it runs once,
 * the pointers known from a list (pack_known).
 *
 * Play: tgr_pack_load copies the regions' bytes into the objects, the arena
 * into one allocation, makes the pointers from the relocations, and keeps
 * each file's range as converted for tgr_pack_reset.  Nothing of the
 * cartridge is read, and nothing is converted. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host.h"
#include "plat.h"
#include "pack.h"
#include "packrt.h"
#include "tgr_syms.h"

int tgr_converting;

#define ARENA_MAX   ((size_t)1 << 30)           /* address space reserved for the arena */
#define ARENA_SEC   0x3FFFFFu                   /* a relocation's section: the arena (else a region's index) */
enum { K_ARENA, K_OBJ, K_FN };                  /* what a pointer points at */
enum { RF_SKIP = 1, RF_ZERO = 2 };              /* a region's bytes: inside another / zeros */

typedef struct PkHead {
    char     magic[8];
    uint64_t hash;                              /* of the object and function tables */
    uint32_t version, ptrsize;
    uint32_t nreg, nfile;
    uint64_t data_bytes, arena_bytes, nreloc;
    uint32_t nfn, pad;
} PkHead;                                       /* 64 bytes */
typedef struct PkReg { uint64_t size; uint32_t flags, cont; } PkReg;                                  /* 16 */
typedef struct PkFile { uint32_t id, hasroot; uint64_t start, end, root; } PkFile;                    /* 32 */
typedef struct PkReloc { uint64_t site; uint32_t tidx, toff; } PkReloc;                                /* 16 */
#define PK_VERSION 1u
static const char PK_MAGIC[8] = { 'T', 'G', 'R', 'P', 'A', 'C', 'K', 1 };

typedef struct Layout { uint64_t regtab, filetab, data, arena, reloc, end; } Layout;

static Layout layout(const PkHead *h)
{
    Layout l;
    l.regtab = sizeof(PkHead);
    l.filetab = l.regtab + (uint64_t)h->nreg * sizeof(PkReg);
    l.data = l.filetab + (uint64_t)h->nfile * sizeof(PkFile);
    l.arena = l.data + ((h->data_bytes + 15) & ~(uint64_t)15);
    l.reloc = l.arena + h->arena_bytes;
    l.end = l.reloc + h->nreloc * sizeof(PkReloc);
    return l;
}

/* ---- the game's objects, as the pack's regions --------------------------------------- */
typedef struct Reg {
    uint8_t *nat;
    uint64_t size;
    uint32_t what, addr;                        /* 0 object, 1 pointer table, 2 gap: its original address */
    uint32_t flags, cont;
} Reg;
static Reg *s_reg;
static uint32_t s_nreg;

static void die(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "tgr: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
}

static void reg_build(void)
{
    uint32_t n = (uint32_t)(tgr_nobjs + tgr_nnatives + tgr_ngaps), k = 0;
    int i;
    free(s_reg);
    s_reg = (Reg *)calloc(n ? n : 1, sizeof *s_reg);
    if (!s_reg)
        die("out of memory");
    for (i = 0; i < tgr_nobjs; i++, k++) {
        s_reg[k].nat = (uint8_t *)tgr_objs[i].nat;
        s_reg[k].size = tgr_objs[i].size;
        s_reg[k].what = 0;
        s_reg[k].addr = tgr_objs[i].addr;
    }
    for (i = 0; i < tgr_nnatives; i++, k++) {
        s_reg[k].nat = (uint8_t *)tgr_natives[i].nat;
        s_reg[k].size = (uint64_t)tgr_natives[i].count * sizeof(void *);
        s_reg[k].what = 1;
        s_reg[k].addr = tgr_natives[i].addr;
    }
    for (i = 0; i < tgr_ngaps; i++, k++) {
        s_reg[k].nat = tgr_gaps[i].nat;
        s_reg[k].size = tgr_gaps[i].size;
        s_reg[k].what = 2;
        s_reg[k].addr = tgr_gaps[i].addr;
    }
    s_nreg = n;
}

static void reg_describe(char *out, size_t n, uint32_t r, uint64_t off)
{
    static const char *kind[] = { "object", "pointer table", "gap" };
    if (r >= s_nreg)
        snprintf(out, n, "region %u", r);
    else
        snprintf(out, n, "%s %08X +0x%llX", kind[s_reg[r].what], s_reg[r].addr, (unsigned long long)off);
}

/* a hash of the object and function tables: a pack goes with the build it was made by */
static uint64_t fnv(uint64_t h, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++) {
        h ^= (v >> (8 * i)) & 0xFF;
        h *= 0x100000001B3ull;
    }
    return h;
}

static uint64_t tables_hash(void)
{
    uint64_t h = 0xCBF29CE484222325ull;
    int i;
    h = fnv(h, PK_VERSION);
    h = fnv(h, sizeof(void *));
    h = fnv(h, (uint64_t)tgr_nobjs);
    for (i = 0; i < tgr_nobjs; i++) {
        const TgrObj *o = &tgr_objs[i];
        h = fnv(h, o->addr); h = fnv(h, o->span); h = fnv(h, o->size); h = fnv(h, o->data);
        h = fnv(h, o->run0); h = fnv(h, o->nruns); h = fnv(h, o->shifted);
    }
    h = fnv(h, (uint64_t)tgr_nnatives);
    for (i = 0; i < tgr_nnatives; i++) {
        const TgrNat *t = &tgr_natives[i];
        h = fnv(h, t->addr); h = fnv(h, t->count); h = fnv(h, t->lifted); h = fnv(h, t->pt);
    }
    h = fnv(h, (uint64_t)tgr_ngaps);
    for (i = 0; i < tgr_ngaps; i++) {
        const TgrGap *g = &tgr_gaps[i];
        h = fnv(h, g->addr); h = fnv(h, g->size); h = fnv(h, g->data);
    }
    h = fnv(h, (uint64_t)tgr_nfns);
    for (i = 0; i < tgr_nfns; i++)
        h = fnv(h, tgr_fns[i].va);
    return h;
}

/* ---- the files ------------------------------------------------------------------------ */
typedef struct File {
    uint32_t id, hasroot;
    uint64_t start, end, root;
    uint8_t *saved;                             /* play: its arena range as converted */
    uint32_t *rsite, *rtgt;                     /* play: its pointers into itself (offsets in the file), for tgr_pack_clone */
    uint32_t nrel, relcap;
} File;
static File *s_file;
static uint32_t s_nfile, s_filecap;
static int s_open;                              /* convert: a file begun and not yet ended */

static File *file_find(uint32_t id)
{
    uint32_t i;
    for (i = 0; i < s_nfile; i++)
        if (s_file[i].id == id)
            return &s_file[i];
    return NULL;
}

/* ---- the arena ------------------------------------------------------------------------ */
static uint8_t *s_arena;                        /* convert: reserved address space; play: the copy */
static size_t s_top, s_commit, s_arena_n;

static void arena_open(uintptr_t hint)
{
    if (sizeof(void *) != 8)
        die("the pack is for 64-bit programs");
    s_arena = (uint8_t *)pkos_reserve(ARENA_MAX, hint);
    if (!s_arena)
        die("cannot reserve the conversion's memory");
    if ((uintptr_t)s_arena & 15)
        die("the conversion's memory is not aligned");
}

void *tgr_pack_alloc(size_t n)
{
    size_t at, end;
    if (!tgr_converting || !s_arena)
        die("tgr_pack_alloc: the game is not converting its data");
    at = (s_top + 15) & ~(size_t)15;
    end = at + n;
    if (end < at || end > ARENA_MAX)
        die("the converted data is larger than %zu MB", ARENA_MAX >> 20);
    if (end > s_commit) {
        size_t to = (end + 0xFFFFF) & ~(size_t)0xFFFFF;
        if (to > ARENA_MAX)
            to = ARENA_MAX;
        if (!pkos_commit(s_arena, s_commit, to))
            die("out of memory for the converted data");
        s_commit = to;
    }
    s_top = end;
    return s_arena + at;
}

void tgr_pack_begin(uint32_t id)
{
    File *f;
    if (!tgr_converting)
        die("tgr_pack_begin: the game is not converting its data");
    if (s_open)
        die("tgr_pack_begin %08X: file %08X is still open", id, s_file[s_nfile - 1].id);
    if (file_find(id))
        die("tgr_pack_begin: file %08X converted twice", id);
    if (s_nfile == s_filecap) {
        s_filecap = s_filecap ? s_filecap * 2 : 64;
        s_file = (File *)realloc(s_file, s_filecap * sizeof *s_file);
        if (!s_file)
            die("out of memory");
    }
    s_top = (s_top + 15) & ~(size_t)15;
    f = &s_file[s_nfile++];
    memset(f, 0, sizeof *f);
    f->id = id;
    f->start = s_top;
    s_open = 1;
}

void tgr_pack_end(void *root)
{
    File *f;
    if (!tgr_converting || !s_open)
        die("tgr_pack_end: no file is open");
    f = &s_file[s_nfile - 1];
    s_top = (s_top + 15) & ~(size_t)15;
    f->end = s_top;
    if (root) {
        uint8_t *r = (uint8_t *)root;
        if (r < s_arena + f->start || r > s_arena + f->end)
            die("tgr_pack_end: file %08X's root is not in its own data", f->id);
        f->hasroot = 1;
        f->root = (uint64_t)(r - s_arena);
    }
    s_open = 0;
}

void *tgr_pack_root(uint32_t id)
{
    File *f = tgr_converting ? NULL : file_find(id);
    return f && f->hasroot ? s_arena + f->root : NULL;
}

void tgr_pack_reset(uint32_t id)
{
    File *f = tgr_converting ? NULL : file_find(id);
    if (f && f->saved && f->end > f->start)
        memcpy(s_arena + f->start, f->saved, (size_t)(f->end - f->start));
}

/* ---- growing buffers ------------------------------------------------------------------ */
typedef struct Buf { uint8_t *p; size_t n, cap; } Buf;

static size_t bput(Buf *b, const void *d, size_t n)
{
    size_t at = b->n;
    if (b->n + n > b->cap) {
        size_t c = b->cap ? b->cap : 1 << 16;
        while (c < b->n + n)
            c *= 2;
        b->p = (uint8_t *)realloc(b->p, c);
        if (!b->p)
            die("out of memory");
        b->cap = c;
    }
    if (d)
        memcpy(b->p + b->n, d, n);
    else
        memset(b->p + b->n, 0, n);
    b->n += n;
    return at;
}

static void bpad16(Buf *b)
{
    while (b->n & 15)
        bput(b, NULL, 1);
}

/* ---- pointers ------------------------------------------------------------------------- */
typedef struct Root { uintptr_t lo, hi; uint32_t idx; } Root;      /* a region not inside another */
typedef struct FnKey { uintptr_t p; uint32_t idx; } FnKey;
static Root *s_root;
static uint32_t s_nroot;
static FnKey *s_fnk;
static uintptr_t s_gmin, s_gmax;                /* every address a pointer to an object or function can be */
static uintptr_t s_arena_lo, s_arena_hi;

static int reg_cmp(const void *a, const void *b)
{
    const Reg *x = &s_reg[*(const uint32_t *)a], *y = &s_reg[*(const uint32_t *)b];
    if ((uintptr_t)x->nat != (uintptr_t)y->nat)
        return (uintptr_t)x->nat < (uintptr_t)y->nat ? -1 : 1;
    if (x->size != y->size)
        return x->size > y->size ? -1 : 1;                 /* the larger first: it holds the other */
    return *(const uint32_t *)a < *(const uint32_t *)b ? -1 : 1;
}

static int fn_cmp(const void *a, const void *b)
{
    const FnKey *x = (const FnKey *)a, *y = (const FnKey *)b;
    if (x->p != y->p)
        return x->p < y->p ? -1 : 1;
    return x->idx < y->idx ? -1 : x->idx > y->idx;
}

/* which regions hold the others (a name inside another object, a gap's part of a bigger array) */
static void reg_nest(void)
{
    uint32_t *ix = (uint32_t *)malloc((s_nreg ? s_nreg : 1) * sizeof *ix), i, cur = 0;
    int have = 0;
    uintptr_t curend = 0;
    if (!ix)
        die("out of memory");
    for (i = 0; i < s_nreg; i++)
        ix[i] = i;
    qsort(ix, s_nreg, sizeof *ix, reg_cmp);
    free(s_root);
    s_root = (Root *)calloc(s_nreg ? s_nreg : 1, sizeof *s_root);
    if (!s_root)
        die("out of memory");
    s_nroot = 0;
    for (i = 0; i < s_nreg; i++) {
        Reg *r = &s_reg[ix[i]];
        uintptr_t lo = (uintptr_t)r->nat, hi = lo + (uintptr_t)r->size;
        r->flags = r->cont = 0;
        if (r->size == 0) {
            r->flags = RF_SKIP;
            r->cont = ix[i];
        } else if (have && lo < curend) {
            if (hi > curend) {
                char a[96], b[96];
                reg_describe(a, sizeof a, cur, 0);
                reg_describe(b, sizeof b, ix[i], 0);
                die("%s and %s overlap without one holding the other", a, b);
            }
            r->flags = RF_SKIP;
            r->cont = cur;
        } else {
            cur = ix[i];
            curend = hi;
            have = 1;
            s_root[s_nroot].lo = lo;
            s_root[s_nroot].hi = hi;
            s_root[s_nroot].idx = ix[i];
            s_nroot++;
        }
    }
    free(ix);
    /* the functions */
    free(s_fnk);
    s_fnk = (FnKey *)malloc((tgr_nfns ? (size_t)tgr_nfns : 1) * sizeof *s_fnk);
    if (!s_fnk)
        die("out of memory");
    for (i = 0; i < (uint32_t)tgr_nfns; i++) {
        s_fnk[i].p = (uintptr_t)tgr_fns[i].fn;
        s_fnk[i].idx = i;
    }
    qsort(s_fnk, (size_t)tgr_nfns, sizeof *s_fnk, fn_cmp);
    s_gmin = (uintptr_t)-1;
    s_gmax = 0;
    for (i = 0; i < s_nroot; i++) {
        if (s_root[i].lo < s_gmin) s_gmin = s_root[i].lo;
        if (s_root[i].hi > s_gmax) s_gmax = s_root[i].hi;
    }
    for (i = 0; i < (uint32_t)tgr_nfns; i++) {
        if (s_fnk[i].p < s_gmin) s_gmin = s_fnk[i].p;
        if (s_fnk[i].p > s_gmax) s_gmax = s_fnk[i].p;
    }
}

/* what the word w points at in this run, if it is a pointer */
static int classify(uint64_t w, uint32_t *kind, uint32_t *idx, uint32_t *off)
{
    uintptr_t p = (uintptr_t)w;
    uint32_t lo, hi;
    if (w < 0x10000)
        return 0;
    if (p >= s_arena_lo && p <= s_arena_hi) {
        *kind = K_ARENA;
        *idx = 0;
        *off = (uint32_t)(p - s_arena_lo);
        return 1;
    }
    if (p < s_gmin || p > s_gmax)
        return 0;
    lo = 0;
    hi = s_nroot;
    while (lo < hi) {                           /* past the last root starting at or before p */
        uint32_t m = (lo + hi) / 2;
        if (s_root[m].lo <= p)
            lo = m + 1;
        else
            hi = m;
    }
    if (lo > 0 && p <= s_root[lo - 1].hi) {     /* (a pointer at a region's end is its own region's, there being none to start there) */
        *kind = K_OBJ;
        *idx = s_root[lo - 1].idx;
        *off = (uint32_t)(p - s_root[lo - 1].lo);
        return 1;
    }
    lo = 0;
    hi = (uint32_t)tgr_nfns;
    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;
        if (s_fnk[m].p < p)
            lo = m + 1;
        else
            hi = m;
    }
    if (lo < (uint32_t)tgr_nfns && s_fnk[lo].p == p) {
        *kind = K_FN;
        *idx = s_fnk[lo].idx;
        *off = 0;
        return 1;
    }
    return 0;
}

/* the words in [mem, mem + n) that may be pointers: relocations to rel */
static void scan(const uint8_t *mem, uint64_t n, uint32_t section, Buf *rel)
{
    uint64_t off = (8 - ((uintptr_t)mem & 7)) & 7;
    for (; off + 8 <= n; off += 8) {
        uint64_t w;
        uint32_t kind, idx, to;
        memcpy(&w, mem + off, 8);
        if (!w || !classify(w, &kind, &idx, &to))
            continue;
        {
            PkReloc r;
            r.site = off | (uint64_t)section << 40 | (uint64_t)kind << 62;
            r.tidx = idx;
            r.toff = to;
            bput(rel, &r, sizeof r);
        }
    }
}

static int all_zero(const uint8_t *p, uint64_t n)
{
    uint64_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t w;
        memcpy(&w, p + i, 8);
        if (w)
            return 0;
    }
    for (; i < n; i++)
        if (p[i])
            return 0;
    return 1;
}

/* the pack of what has been converted, this run's: the bytes as they are, every candidate pointer listed */
static void pack_build(Buf *out)
{
    Buf data = {0}, rel = {0}, tab = {0}, ftab = {0}, ar = {0};
    PkHead h;
    uint32_t i;
    uint64_t used = (s_top + 15) & ~(uint64_t)15;
    if (s_open)
        die("file %08X was begun and never ended", s_file[s_nfile - 1].id);
    s_arena_lo = (uintptr_t)s_arena;
    s_arena_hi = s_arena_lo + (uintptr_t)used;
    reg_nest();
    for (i = 0; i < s_nreg; i++) {
        const Reg *r = &s_reg[i];
        PkReg e;
        e.size = r->size;
        e.flags = r->flags;
        e.cont = r->cont;
        if (!(e.flags & RF_SKIP) && all_zero(r->nat, r->size)) {
            e.flags |= RF_ZERO;
        } else if (!(e.flags & RF_SKIP)) {
            bput(&data, r->nat, (size_t)r->size);
            scan(r->nat, r->size, i, &rel);
        }
        bput(&tab, &e, sizeof e);
    }
    bpad16(&data);
    bput(&ar, s_arena, (size_t)used);
    scan(s_arena, used, ARENA_SEC, &rel);
    for (i = 0; i < s_nfile; i++) {
        PkFile f;
        f.id = s_file[i].id;
        f.hasroot = s_file[i].hasroot;
        f.start = s_file[i].start;
        f.end = s_file[i].end;
        f.root = s_file[i].root;
        bput(&ftab, &f, sizeof f);
    }
    memset(&h, 0, sizeof h);
    memcpy(h.magic, PK_MAGIC, 8);
    h.hash = tables_hash();
    h.version = PK_VERSION;
    h.ptrsize = (uint32_t)sizeof(void *);
    h.nreg = s_nreg;
    h.nfile = s_nfile;
    h.data_bytes = data.n;
    h.arena_bytes = ar.n;
    h.nreloc = rel.n / sizeof(PkReloc);
    h.nfn = (uint32_t)tgr_nfns;
    memset(out, 0, sizeof *out);
    bput(out, &h, sizeof h);
    bput(out, tab.p, tab.n);
    bput(out, ftab.p, ftab.n);
    bput(out, data.p, data.n);
    bput(out, ar.p, ar.n);
    bput(out, rel.p, rel.n);
    free(data.p); free(rel.p); free(tab.p); free(ftab.p); free(ar.p);
}

/* ---- the second run's pack against this one's ----------------------------------------- */
static void file_at(uint64_t off, char *out, size_t n)
{
    uint32_t i;
    for (i = 0; i < s_nfile; i++)
        if (off >= s_file[i].start && off < s_file[i].end) {
            snprintf(out, n, "file %08X +0x%llX", s_file[i].id, (unsigned long long)(off - s_file[i].start));
            return;
        }
    snprintf(out, n, "the arena outside the files");
}

static void words_differ(const uint8_t *a, const uint8_t *b, uint64_t n, uint32_t region, int *left)
{
    uint64_t off;
    for (off = 0; off + 8 <= n && *left > 0; off += 8) {
        uint64_t x, y;
        char where[160];
        memcpy(&x, a + off, 8);
        memcpy(&y, b + off, 8);
        if (x == y)
            continue;
        if (region == ARENA_SEC)
            file_at(off, where, sizeof where);
        else
            reg_describe(where, sizeof where, region, off);
        fprintf(stderr, "tgr: convert: %s differs between the two runs: %016llX and %016llX "
                "(a pointer to something that is not the arena, an object or a function, or a value that changes)\n",
                where, (unsigned long long)x, (unsigned long long)y);
        (*left)--;
    }
}

static uint64_t reloc_key(const PkReloc *r) { return r->site & 0x3FFFFFFFFFFFFFFFull; }   /* (section, offset) */

/* a's pack made final from the two runs': the pointers both found, their words zero;
 * 1 when what is left is the same in both, else what differs, and 0 */
static int pack_merge(Buf *a, const uint8_t *b0, size_t bn)
{
    PkHead ha, hb;
    Layout la, lb;
    uint8_t *b;
    uint64_t *da, na, nb, i, j, dat;
    uint32_t r;
    Buf keep = {0};
    int left = 24, ok = 1;
    if (bn < sizeof hb) {
        fprintf(stderr, "tgr: convert: the second run's pack is %zu bytes\n", bn);
        return 0;
    }
    memcpy(&ha, a->p, sizeof ha);
    memcpy(&hb, b0, sizeof hb);
    la = layout(&ha);
    lb = layout(&hb);
    na = ha.nreloc;
    nb = hb.nreloc;
    hb.nreloc = ha.nreloc;
    if (lb.end != bn || memcmp(&ha, &hb, sizeof ha) || bn < la.reloc) {
        fprintf(stderr, "tgr: convert: the two runs converted different amounts: %llu and %llu bytes in the arena, %u and %u files\n",
                (unsigned long long)ha.arena_bytes, (unsigned long long)hb.arena_bytes, ha.nfile, hb.nfile);
        return 0;
    }
    lb = layout(&hb);
    if (memcmp(a->p + la.regtab, b0 + lb.regtab, la.data - la.regtab)) {
        fprintf(stderr, "tgr: convert: the two runs' files (or the objects they store) differ\n");
        return 0;
    }
    if (!(b = (uint8_t *)malloc(bn)))
        die("out of memory");
    memcpy(b, b0, bn);
    lb = layout(&hb);
    /* where each region's bytes are in the pack's data */
    da = (uint64_t *)calloc(ha.nreg ? ha.nreg : 1, sizeof *da);
    if (!da)
        die("out of memory");
    for (r = 0, dat = 0; r < ha.nreg; r++) {
        PkReg e;
        memcpy(&e, a->p + la.regtab + (uint64_t)r * sizeof e, sizeof e);
        da[r] = (e.flags & (RF_SKIP | RF_ZERO)) ? ~0ull : dat;
        if (!(e.flags & (RF_SKIP | RF_ZERO)))
            dat += e.size;
    }
    /* the pointers both runs found, at the same word and to the same thing */
    for (i = 0, j = 0; i < na && j < nb;) {
        PkReloc x, y;
        uint64_t kx, ky;
        memcpy(&x, a->p + la.reloc + i * sizeof x, sizeof x);
        memcpy(&y, b + lb.reloc + j * sizeof y, sizeof y);
        kx = reloc_key(&x);
        ky = reloc_key(&y);
        if (kx < ky) {
            i++;
        } else if (kx > ky) {
            j++;
        } else {
            if (memcmp(&x, &y, sizeof x)) {
                char w[160];
                uint32_t sec = (uint32_t)(x.site >> 40) & ARENA_SEC;
                if (sec == ARENA_SEC)
                    file_at(x.site & 0xFFFFFFFFFFull, w, sizeof w);
                else
                    reg_describe(w, sizeof w, sec, x.site & 0xFFFFFFFFFFull);
                fprintf(stderr, "tgr: convert: %s is a pointer to different things in the two runs (%u+%u, %u+%u)\n",
                        w, x.tidx, x.toff, y.tidx, y.toff);
                ok = 0;
            } else {
                uint32_t sec = (uint32_t)(x.site >> 40) & ARENA_SEC;
                uint64_t off = x.site & 0xFFFFFFFFFFull, pa, pb;
                if (sec == ARENA_SEC) {
                    pa = la.arena + off;
                    pb = lb.arena + off;
                } else {
                    pa = la.data + da[sec] + off;
                    pb = lb.data + da[sec] + off;
                }
                memset(a->p + pa, 0, 8);
                memset(b + pb, 0, 8);
                bput(&keep, &x, sizeof x);
            }
            i++;
            j++;
        }
    }
    /* what is left is the same in both */
    for (r = 0; r < ha.nreg; r++) {
        PkReg e;
        memcpy(&e, a->p + la.regtab + (uint64_t)r * sizeof e, sizeof e);
        if (!(e.flags & (RF_SKIP | RF_ZERO)))
            words_differ(a->p + la.data + da[r], b + lb.data + da[r], e.size, r, &left);
    }
    words_differ(a->p + la.arena, b + lb.arena, ha.arena_bytes, ARENA_SEC, &left);
    if (left < 24)
        ok = 0;
    else if (memcmp(a->p + la.data, b + lb.data, (size_t)ha.data_bytes) ||
             memcmp(a->p + la.arena, b + lb.arena, (size_t)ha.arena_bytes)) {
        fprintf(stderr, "tgr: convert: the two runs' bytes differ (not in a whole word)\n");
        ok = 0;
    }
    free(da);
    free(b);
    if (ok) {                                   /* the pack: the pointers both found */
        ha.nreloc = keep.n / sizeof(PkReloc);
        memcpy(a->p, &ha, sizeof ha);
        a->n = la.reloc;
        bput(a, keep.p, keep.n);
    }
    free(keep.p);
    return ok;
}

/* ---- convert -------------------------------------------------------------------------- */
static uint8_t *read_all(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    uint8_t *p;
    long len;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len < 0 || !(p = (uint8_t *)malloc((size_t)len ? (size_t)len : 1)) || fread(p, 1, (size_t)len, f) != (size_t)len) {
        fclose(f);
        return NULL;
    }
    fclose(f);
    *n = (size_t)len;
    return p;
}

static int write_all(const char *path, const void *p, size_t n)
{
    FILE *f = fopen(path, "wb");
    int ok;
    if (!f)
        return 0;
    ok = fwrite(p, 1, n, f) == n;
    ok = fclose(f) == 0 && ok;
    if (!ok)
        remove(path);
    return ok;
}

/* one run's pack made final with the list of where its pointers are (release/sites.py: "TGRSITES", the
 * tables' hash, the count, then each relocation's site in the pack's order): a candidate the list does not
 * have is plain data, and one it has must be there, a pointer to the same kind of thing.  1 when all are */
static int pack_known(Buf *a, const char *path)
{
    size_t n = 0;
    uint8_t *s = read_all(path, &n);
    uint64_t hd[2], i, j = 0, dat = 0, *da;
    PkHead h;
    Layout l;
    Buf keep = {0};
    uint32_t r;
    memcpy(&h, a->p, sizeof h);
    l = layout(&h);
    if (!s || n < 24 || memcmp(s, "TGRSITES", 8) || (memcpy(hd, s + 8, 16), hd[0] != h.hash) || n != 24 + hd[1] * 8) {
        fprintf(stderr, "tgr: convert: %s is not this build's list of pointers\n", path);
        free(s);
        return 0;
    }
    if (!(da = (uint64_t *)calloc(h.nreg ? h.nreg : 1, sizeof *da)))
        die("out of memory");
    for (r = 0; r < h.nreg; r++) {
        PkReg e;
        memcpy(&e, a->p + l.regtab + (uint64_t)r * sizeof e, sizeof e);
        da[r] = dat;
        if (!(e.flags & (RF_SKIP | RF_ZERO)))
            dat += e.size;
    }
    for (i = 0; i < hd[1]; i++) {
        PkReloc x;
        uint64_t want, off;
        uint32_t sec;
        memcpy(&want, s + 24 + i * 8, 8);
        for (;; j++) {
            if (j == h.nreloc) {
                fprintf(stderr, "tgr: convert: a pointer the list has is not in the data (%llu of %llu)\n",
                        (unsigned long long)i, (unsigned long long)hd[1]);
                free(s);
                free(da);
                free(keep.p);
                return 0;
            }
            memcpy(&x, a->p + l.reloc + j * sizeof x, sizeof x);
            if (x.site == want)
                break;
        }
        j++;
        sec = (uint32_t)(want >> 40) & ARENA_SEC;
        off = want & 0xFFFFFFFFFFull;
        memset(a->p + (sec == ARENA_SEC ? l.arena + off : l.data + da[sec] + off), 0, 8);
        bput(&keep, &x, sizeof x);
    }
    h.nreloc = hd[1];
    memcpy(a->p, &h, sizeof h);
    a->n = l.reloc;
    bput(a, keep.p, keep.n);
    free(keep.p);
    free(da);
    free(s);
    return 1;
}

/* the second run: the same process again, its arena elsewhere */
static intptr_t start_second(const char *tmp)
{
    char exe[2048], base[32];
    const char *argv[4];
    intptr_t p;
    if (!pkos_exe_path(exe, sizeof exe)) {
        fprintf(stderr, "tgr: convert: cannot find this program's file to run it a second time\n");
        return 0;
    }
    snprintf(base, sizeof base, "%llX", (unsigned long long)(uintptr_t)s_arena);
    pkos_setenv("TGR_CONVERT_AVOID", base);
    pkos_setenv("TGR_CONVERT_LIB", TGR_PACK_LIB);
    argv[0] = exe;
    argv[1] = "--convert-pass2";
    argv[2] = tmp;
    argv[3] = NULL;
    p = pkos_spawn(exe, argv);
    pkos_setenv("TGR_CONVERT_AVOID", NULL);
    pkos_setenv("TGR_CONVERT_LIB", NULL);
    if (!p)
        fprintf(stderr, "tgr: convert: cannot start %s a second time\n", exe);
    return p;
}

int tgr_convert(const char *out, int pass2)
{
    char path[1200], tmp[1300];
    const char *known = getenv(TGR_SITES_ENV);
    Buf pk = {0};
    intptr_t second = 0;
    int st;
    if (pass2) {
        const char *avoid = getenv("TGR_CONVERT_AVOID");
        uintptr_t a = avoid ? (uintptr_t)strtoull(avoid, NULL, 16) : 0;
        snprintf(path, sizeof path, "%s", out);
        tgr_converting = 1;
        (void)malloc(((size_t)1 << 21) + 4096 * ((size_t)(a >> 12) % 61));   /* the heap elsewhere too */
        arena_open(a ? a + ((uintptr_t)1 << 36) : 0);
        if ((uintptr_t)s_arena == a)
            die("convert: the second run's arena is where the first's is");
    } else {
        if (pkos_is_dir(out))
            snprintf(path, sizeof path, "%s/%s", out, TGR_PACK_NAME);
        else
            snprintf(path, sizeof path, "%s", out);
        snprintf(tmp, sizeof tmp, "%s.pass2", path);
        tgr_converting = 1;
        arena_open(0);
    }
    if (!tgr_romdata_load())
        return 1;
    reg_build();
    if (!pass2 && !known && !(second = start_second(tmp)))
        return 1;
    tgr_lift();                                 /* (what it reads of the cartridge and what it builds: the game's) */
    tgr_conv_sin();
    tgr_conv_startup();
    tgr_conv_tracks();
    tgr_conv_cars();
    tgr_conv_models();
    tgr_conv_front();
    tgr_conv_sounds();
    pack_build(&pk);
    if (pass2) {                                /* for the first run: the pack, and where its arena was */
        uint64_t base = (uint64_t)(uintptr_t)s_arena;
        bput(&pk, &base, sizeof base);
        return write_all(path, pk.p, pk.n) ? 0 : (fprintf(stderr, "tgr: cannot write %s\n", path), 1);
    }
    if (known) {                                /* the one run: what it took is let go, the program goes on */
        st = pack_known(&pk, known) && write_all(path, pk.p, pk.n);
        if (!st)
            fprintf(stderr, "tgr: convert: %s not written\n", path);
        free(pk.p);
        pkos_release(s_arena, ARENA_MAX);
        s_arena = NULL;
        return !st;
    }
    st = pkos_wait(second);
    {
        size_t bn = 0;
        uint8_t *b = st == 0 ? read_all(tmp, &bn) : NULL;
        uint64_t base = 0;
        remove(tmp);
        if (st != 0 || !b || bn < sizeof base) {
            fprintf(stderr, "tgr: convert: the second run failed (%d)\n", st);
            return 1;
        }
        bn -= sizeof base;
        memcpy(&base, b + bn, sizeof base);
        if (base == (uint64_t)(uintptr_t)s_arena) {
            fprintf(stderr, "tgr: convert: the second run's arena was where the first's was; pointers cannot be told apart\n");
            return 1;
        }
        if (!pack_merge(&pk, b, bn)) {
            fprintf(stderr, "tgr: convert: the data is not the same in two runs; not written\n");
            return 1;
        }
        free(b);
    }
    if (!write_all(path, pk.p, pk.n)) {
        fprintf(stderr, "tgr: cannot write %s\n", path);
        return 1;
    }
    {
        PkHead h;
        memcpy(&h, pk.p, sizeof h);
        fprintf(stderr, "tgr: %s: %zu bytes (%u regions, %u files, arena %llu bytes, %llu pointers)\n", path, pk.n, h.nreg,
                h.nfile, (unsigned long long)h.arena_bytes, (unsigned long long)h.nreloc);
    }
    return 0;
}

/* ---- play ----------------------------------------------------------------------------- */
static const uint8_t *s_embed;
static size_t s_embed_n;

void tgr_pack_embed(const void *p, size_t n)
{
    s_embed = (const uint8_t *)p;
    s_embed_n = n;
}

#ifdef TGR_PACK_EMBED
extern const uint8_t tgr_pack_blob[], tgr_pack_blob_end[];
#endif

static int file_cmp(const void *a, const void *b)
{
    uint64_t x = s_file[*(const uint32_t *)a].start, y = s_file[*(const uint32_t *)b].start;
    return x < y ? -1 : x > y;
}

/* A private copy of a file as converted, for what the game changes in one place
 * of many (a car's paint on each slot).  *mem is the caller's: NULL at first,
 * then what the last clone left (reused when the file fits, else grown); a
 * 16-byte header holds its size and the copy follows.  The copy's pointers into
 * itself are moved with it (the file's own pointers kept at load); those at
 * objects, functions and other files are as converted.  (A pointer one past the
 * file's last byte is the next thing's.) */
void *tgr_pack_clone(uint32_t id, void **mem)
{
    File *f = tgr_converting || !mem ? NULL : file_find(id);
    size_t n, *hd;
    uint8_t *c;
    uint32_t i;
    if (!f || !f->saved || f->end <= f->start)
        return NULL;
    n = (size_t)(f->end - f->start);
    hd = (size_t *)*mem;
    if (!hd || hd[0] < n) {
        hd = (size_t *)realloc(hd, 16 + n);
        if (!hd)
            return NULL;
        hd[0] = n;
        *mem = hd;
    }
    c = (uint8_t *)hd + 16;
    memcpy(c, f->saved, n);
    for (i = 0; i < f->nrel; i++) {
        void *v = c + f->rtgt[i];
        memcpy(c + f->rsite[i], &v, sizeof v);
    }
    return f->hasroot ? c + (f->root - f->start) : NULL;
}

void tgr_pack_clone_free(void *mem)
{
    free(mem);
}

int tgr_pack_load(void)
{
    const uint8_t *p = NULL;
    uint8_t *own = NULL;
    size_t n = 0;
    PkHead h;
    Layout l;
    const char *e = getenv(TGR_PACK_ENV);
    char path[1100];
    uint32_t i;
    uint64_t k, dat = 0;
    uint32_t *order = NULL;
#ifdef TGR_PACK_EMBED
    if (!s_embed)
        tgr_pack_embed(tgr_pack_blob, (size_t)(tgr_pack_blob_end - tgr_pack_blob));
#endif
    if (e) {
        snprintf(path, sizeof path, "%s", e);
    } else if (s_embed) {
        path[0] = 0;
    } else {
        snprintf(path, sizeof path, "%s/%s", host_resource_dir(), TGR_PACK_NAME);
    }
    if (path[0]) {
        if (!(own = read_all(path, &n))) {
            fprintf(stderr, "tgr: no game data at %s\n", path);
            return 0;
        }
        p = own;
    } else {
        p = s_embed;
        n = s_embed_n;
    }
    if (n < sizeof h) {
        fprintf(stderr, "tgr: the game's data is not a pack\n");
        goto bad;
    }
    memcpy(&h, p, sizeof h);
    if (memcmp(h.magic, PK_MAGIC, 8) || h.version != PK_VERSION || h.ptrsize != sizeof(void *)) {
        fprintf(stderr, "tgr: %s is not this game's data\n", path[0] ? path : "the game's data");
        goto bad;
    }
    reg_build();
    if (h.hash != tables_hash() || h.nreg != s_nreg || h.nfn != (uint32_t)tgr_nfns) {
        fprintf(stderr, "tgr: %s was made for another build of the game; start it from its own program, which converts it again\n", path[0] ? path : "the game's data");
        goto bad;
    }
    l = layout(&h);
    if (l.end != n) {
        fprintf(stderr, "tgr: the game's data is damaged (%zu bytes, expected %llu)\n", n, (unsigned long long)l.end);
        goto bad;
    }
    /* the objects */
    for (i = 0; i < s_nreg; i++) {
        PkReg r;
        memcpy(&r, p + l.regtab + (uint64_t)i * sizeof r, sizeof r);
        if (r.size != s_reg[i].size)
            goto damaged;
        if (r.flags & RF_SKIP)
            continue;
        if (r.flags & RF_ZERO) {
            memset(s_reg[i].nat, 0, (size_t)r.size);
        } else {
            if (dat + r.size > h.data_bytes)
                goto damaged;
            memcpy(s_reg[i].nat, p + l.data + dat, (size_t)r.size);
            dat += r.size;
        }
    }
    /* the arena */
    free(s_arena);
    s_arena_n = (size_t)h.arena_bytes;
    s_arena = (uint8_t *)malloc(s_arena_n ? s_arena_n : 16);
    if (!s_arena || ((uintptr_t)s_arena & 15)) {
        fprintf(stderr, "tgr: out of memory for the game's data\n");
        goto bad;
    }
    memcpy(s_arena, p + l.arena, s_arena_n);
    /* the files */
    free(s_file);
    s_nfile = h.nfile;
    s_file = (File *)calloc(s_nfile ? s_nfile : 1, sizeof *s_file);
    if (!s_file)
        goto damaged;
    for (i = 0; i < s_nfile; i++) {
        PkFile f;
        memcpy(&f, p + l.filetab + (uint64_t)i * sizeof f, sizeof f);
        if (f.start > f.end || f.end > s_arena_n || (f.hasroot && f.root > s_arena_n))
            goto damaged;
        s_file[i].id = f.id;
        s_file[i].hasroot = f.hasroot;
        s_file[i].start = f.start;
        s_file[i].end = f.end;
        s_file[i].root = f.root;
    }
    /* the pointers (the files by where they start, to find which a word is in) */
    order = (uint32_t *)malloc((s_nfile ? s_nfile : 1) * sizeof *order);
    if (!order)
        goto damaged;
    for (i = 0; i < s_nfile; i++)
        order[i] = i;
    qsort(order, s_nfile, sizeof *order, file_cmp);
    for (k = 0; k < h.nreloc; k++) {
        PkReloc r;
        uint32_t sec, kind;
        uint64_t off, size;
        uint8_t *at;
        void *v;
        memcpy(&r, p + l.reloc + k * sizeof r, sizeof r);
        sec = (uint32_t)(r.site >> 40) & ARENA_SEC;
        kind = (uint32_t)(r.site >> 62);
        off = r.site & 0xFFFFFFFFFFull;
        if (sec == ARENA_SEC) {
            at = s_arena;
            size = s_arena_n;
        } else if (sec < s_nreg) {
            at = s_reg[sec].nat;
            size = s_reg[sec].size;
        } else {
            goto damaged;
        }
        if (off + 8 > size)
            goto damaged;
        if (kind == K_ARENA && r.toff <= s_arena_n)
            v = s_arena + r.toff;
        else if (kind == K_OBJ && r.tidx < s_nreg && r.toff <= s_reg[r.tidx].size)
            v = s_reg[r.tidx].nat + r.toff;
        else if (kind == K_FN && r.tidx < (uint32_t)tgr_nfns)
            v = tgr_fns[r.tidx].fn;
        else
            goto damaged;
        memcpy(at + off, &v, sizeof v);
        if (sec == ARENA_SEC && kind == K_ARENA) {     /* a pointer of a file into itself: tgr_pack_clone moves it */
            uint32_t lo = 0, hi = s_nfile;
            while (lo < hi) {                          /* the last file starting at or before the word */
                uint32_t m = (lo + hi) / 2;
                if (s_file[order[m]].start <= off)
                    lo = m + 1;
                else
                    hi = m;
            }
            if (lo > 0) {
                File *f = &s_file[order[lo - 1]];
                if (off < f->end && r.toff >= f->start && r.toff < f->end) {
                    if (f->nrel == f->relcap) {
                        f->relcap = f->relcap ? f->relcap * 2 : 256;
                        f->rsite = (uint32_t *)realloc(f->rsite, f->relcap * sizeof *f->rsite);
                        f->rtgt = (uint32_t *)realloc(f->rtgt, f->relcap * sizeof *f->rtgt);
                        if (!f->rsite || !f->rtgt)
                            goto damaged;
                    }
                    f->rsite[f->nrel] = (uint32_t)(off - f->start);
                    f->rtgt[f->nrel] = (uint32_t)(r.toff - f->start);
                    f->nrel++;
                }
            }
        }
    }
    /* each file as converted, for tgr_pack_reset */
    for (i = 0; i < s_nfile; i++) {
        File *f = &s_file[i];
        if (f->end > f->start && (f->saved = (uint8_t *)malloc((size_t)(f->end - f->start))))
            memcpy(f->saved, s_arena + f->start, (size_t)(f->end - f->start));
    }
    free(order);
    free(own);
    return 1;
damaged:
    fprintf(stderr, "tgr: the game's data is damaged\n");
bad:
    free(order);
    free(own);
    return 0;
}
