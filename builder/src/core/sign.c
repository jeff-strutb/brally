/* sign.c: SHA-256 (FIPS 180-4) and ECDSA over P-256 (FIPS 186-5), for signing Android
 * packages. Keys and signatures are made on the player's own machine for his own build:
 * nothing here is written to withstand another program timing it. */
#include <string.h>
#include "rb_int.h"

/* ---- SHA-256 --------------------------------------------------------------------------- */
static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static uint32_t ror(uint32_t v, int n) { return v >> n | v << (32 - n); }

static void sha_block(rb_sha256 *s, const uint8_t *p)
{
    uint32_t w[64], v[8], t1, t2;
    int i;
    for (i = 0; i < 16; i++, p += 4)
        w[i] = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
    for (; i < 64; i++)
        w[i] = w[i - 16] + w[i - 7] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) +
               (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
    memcpy(v, s->h, sizeof v);
    for (i = 0; i < 64; i++) {
        t1 = v[7] + (ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
        t2 = (ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof v[0]);
        v[4] += t1;
        v[0] = t1 + t2;
    }
    for (i = 0; i < 8; i++)
        s->h[i] += v[i];
}

void rb_sha256_init(rb_sha256 *s)
{
    static const uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(s->h, h, sizeof h);
    s->len = 0;
}

void rb_sha256_update(rb_sha256 *s, const void *v, size_t n)
{
    const uint8_t *p = v;
    size_t at = (size_t)(s->len & 63);
    s->len += n;
    if (at) {
        size_t k = 64 - at < n ? 64 - at : n;
        memcpy(s->buf + at, p, k);
        p += k;
        n -= k;
        if (at + k < 64)
            return;
        sha_block(s, s->buf);
    }
    for (; n >= 64; p += 64, n -= 64)
        sha_block(s, p);
    if (n)
        memcpy(s->buf, p, n);
}

void rb_sha256_final(rb_sha256 *s, uint8_t out[32])
{
    static const uint8_t pad[64] = { 0x80 };
    uint64_t bits = s->len * 8;
    uint8_t b[8];
    int i;
    for (i = 0; i < 8; i++)
        b[i] = (uint8_t)(bits >> (56 - 8 * i));
    rb_sha256_update(s, pad, 1 + ((119 - (size_t)(s->len & 63)) & 63));
    rb_sha256_update(s, b, 8);
    for (i = 0; i < 32; i++)
        out[i] = (uint8_t)(s->h[i / 4] >> (24 - 8 * (i % 4)));
}

/* HMAC-SHA-256 with a 32-byte key over up to three pieces */
static void hmac(const uint8_t key[32], const void *a, size_t na, const void *b, size_t nb, const void *c, size_t nc, uint8_t out[32])
{
    rb_sha256 s;
    uint8_t pad[64], in[32];
    int i;
    for (i = 0; i < 64; i++)
        pad[i] = (i < 32 ? key[i] : 0) ^ 0x36;
    rb_sha256_init(&s);
    rb_sha256_update(&s, pad, 64);
    rb_sha256_update(&s, a, na);
    rb_sha256_update(&s, b, nb);
    rb_sha256_update(&s, c, nc);
    rb_sha256_final(&s, in);
    for (i = 0; i < 64; i++)
        pad[i] ^= 0x36 ^ 0x5c;
    rb_sha256_init(&s);
    rb_sha256_update(&s, pad, 64);
    rb_sha256_update(&s, in, 32);
    rb_sha256_final(&s, out);
}

/* ---- numbers of 256 bits, by a modulus --------------------------------------------------- */
typedef unsigned __int128 u128;
typedef struct num { uint64_t w[4]; } num;                 /* the lowest word first */
typedef struct mod { num m, one, rr; uint64_t inv; } mod;   /* one, rr: 2^256 and 2^512 by m */

static const num P = { { 0xffffffffffffffffull, 0x00000000ffffffffull, 0, 0xffffffff00000001ull } };
static const num N = { { 0xf3b9cac2fc632551ull, 0xbce6faada7179e84ull, 0xffffffffffffffffull, 0xffffffff00000000ull } };
static const num B = { { 0x3bce3c3e27d2604bull, 0x651d06b0cc53b0f6ull, 0xb3ebbd55769886bcull, 0x5ac635d8aa3a93e7ull } };
static const num GX = { { 0xf4a13945d898c296ull, 0x77037d812deb33a0ull, 0xf8bce6e563a440f2ull, 0x6b17d1f2e12c4247ull } };
static const num GY = { { 0xcbb6406837bf51f5ull, 0x2bce33576b315eceull, 0x8ee7eb4a7c0f9e16ull, 0x4fe342e2fe1a7f9bull } };

static int is_zero(const num *a) { return !(a->w[0] | a->w[1] | a->w[2] | a->w[3]); }
static int same(const num *a, const num *b) { return !memcmp(a, b, sizeof *a); }

static int less(const num *a, const num *b)
{
    int i;
    for (i = 3; i >= 0; i--)
        if (a->w[i] != b->w[i])
            return a->w[i] < b->w[i];
    return 0;
}

static uint64_t sub_raw(num *r, const num *a, const num *b)
{
    uint64_t borrow = 0;
    int i;
    for (i = 0; i < 4; i++) {
        u128 d = (u128)a->w[i] - b->w[i] - borrow;
        r->w[i] = (uint64_t)d;
        borrow = (uint64_t)(d >> 64) & 1;
    }
    return borrow;
}

static uint64_t add_raw(num *r, const num *a, const num *b)
{
    u128 c = 0;
    int i;
    for (i = 0; i < 4; i++) {
        c += (u128)a->w[i] + b->w[i];
        r->w[i] = (uint64_t)c;
        c >>= 64;
    }
    return (uint64_t)c;
}

static void add_mod(num *r, const num *a, const num *b, const mod *m)
{
    if (add_raw(r, a, b) || !less(r, &m->m))
        sub_raw(r, r, &m->m);
}

static void sub_mod(num *r, const num *a, const num *b, const mod *m)
{
    if (sub_raw(r, a, b))
        add_raw(r, r, &m->m);
}

/* a b / 2^256 (Montgomery's product) */
static void mul(num *r, const num *a, const num *b, const mod *m)
{
    uint64_t t[6] = { 0 }, q;
    num x;
    u128 c;
    int i, j;
    for (i = 0; i < 4; i++) {
        for (c = 0, j = 0; j < 4; j++) {
            c += (u128)a->w[j] * b->w[i] + t[j];
            t[j] = (uint64_t)c;
            c >>= 64;
        }
        c += t[4];
        t[4] = (uint64_t)c;
        t[5] = (uint64_t)(c >> 64);
        q = t[0] * m->inv;
        c = ((u128)q * m->m.w[0] + t[0]) >> 64;
        for (j = 1; j < 4; j++) {
            c += (u128)q * m->m.w[j] + t[j];
            t[j - 1] = (uint64_t)c;
            c >>= 64;
        }
        c += t[4];
        t[3] = (uint64_t)c;
        t[4] = t[5] + (uint64_t)(c >> 64);
    }
    memcpy(x.w, t, sizeof x.w);
    if (t[4] || !less(&x, &m->m))
        sub_raw(&x, &x, &m->m);
    *r = x;
}

static void mod_init(mod *m, const num *v)
{
    int i;
    num x = { { 1 } };
    m->m = *v;
    m->inv = 1;
    for (i = 0; i < 6; i++)                                /* -1/m by 2^64 */
        m->inv *= 2 - v->w[0] * m->inv;
    m->inv = 0 - m->inv;
    for (i = 0; i < 512; i++) {
        add_mod(&x, &x, &x, m);
        if (i == 255)
            m->one = x;
    }
    m->rr = x;
}

static void to_mont(num *r, const num *a, const mod *m) { mul(r, a, &m->rr, m); }
static void from_mont(num *r, const num *a, const mod *m)
{
    static const num one = { { 1 } };
    mul(r, a, &one, m);
}

/* 1/a (a^(m-2)) of a number in Montgomery's form */
static void inverse(num *r, const num *a, const mod *m)
{
    static const num two = { { 2 } };
    num e, x = m->one;
    int i;
    sub_raw(&e, &m->m, &two);
    for (i = 255; i >= 0; i--) {
        mul(&x, &x, &x, m);
        if (e.w[i / 64] >> (i % 64) & 1)
            mul(&x, &x, a, m);
    }
    *r = x;
}

static void from_bytes(num *r, const uint8_t b[32])
{
    int i;
    memset(r, 0, sizeof *r);
    for (i = 0; i < 32; i++)
        r->w[(31 - i) / 8] |= (uint64_t)b[i] << (8 * ((31 - i) % 8));
}

static void to_bytes(uint8_t b[32], const num *a)
{
    int i;
    for (i = 0; i < 32; i++)
        b[i] = (uint8_t)(a->w[(31 - i) / 8] >> (8 * ((31 - i) % 8)));
}

/* ---- the curve: points as X/Z^2, Y/Z^3, in Montgomery's form; Z 0 is the point at infinity -- */
typedef struct pt { num x, y, z; } pt;

static void dbl(pt *r, const pt *p, const mod *f)
{
    num d, g, b, a, t, u, x, y, z;
    if (is_zero(&p->z) || is_zero(&p->y)) {
        memset(r, 0, sizeof *r);
        return;
    }
    mul(&d, &p->z, &p->z, f);
    mul(&g, &p->y, &p->y, f);
    mul(&b, &p->x, &g, f);
    sub_mod(&t, &p->x, &d, f);
    add_mod(&u, &p->x, &d, f);
    mul(&t, &t, &u, f);
    add_mod(&a, &t, &t, f);
    add_mod(&a, &a, &t, f);                                 /* 3 (X - Z^2) (X + Z^2) */
    add_mod(&b, &b, &b, f);
    add_mod(&b, &b, &b, f);                                 /* 4 X Y^2 */
    mul(&x, &a, &a, f);
    sub_mod(&x, &x, &b, f);
    sub_mod(&x, &x, &b, f);
    mul(&z, &p->y, &p->z, f);
    add_mod(&z, &z, &z, f);
    sub_mod(&t, &b, &x, f);
    mul(&y, &a, &t, f);
    mul(&g, &g, &g, f);
    add_mod(&g, &g, &g, f);
    add_mod(&g, &g, &g, f);
    add_mod(&g, &g, &g, f);                                 /* 8 Y^4 */
    sub_mod(&y, &y, &g, f);
    r->x = x;
    r->y = y;
    r->z = z;
}

static void add(pt *r, const pt *p, const pt *q, const mod *f)
{
    num zp, zq, up, uq, sp, sq, h, s, hh, hhh, v, x, y, z;
    if (is_zero(&p->z)) {
        *r = *q;
        return;
    }
    if (is_zero(&q->z)) {
        *r = *p;
        return;
    }
    mul(&zp, &p->z, &p->z, f);
    mul(&zq, &q->z, &q->z, f);
    mul(&up, &p->x, &zq, f);
    mul(&uq, &q->x, &zp, f);
    mul(&sp, &p->y, &zq, f);
    mul(&sp, &sp, &q->z, f);
    mul(&sq, &q->y, &zp, f);
    mul(&sq, &sq, &p->z, f);
    if (same(&up, &uq)) {
        if (same(&sp, &sq))
            dbl(r, p, f);
        else
            memset(r, 0, sizeof *r);
        return;
    }
    sub_mod(&h, &uq, &up, f);
    sub_mod(&s, &sq, &sp, f);
    mul(&hh, &h, &h, f);
    mul(&hhh, &hh, &h, f);
    mul(&v, &up, &hh, f);
    mul(&x, &s, &s, f);
    sub_mod(&x, &x, &hhh, f);
    sub_mod(&x, &x, &v, f);
    sub_mod(&x, &x, &v, f);
    sub_mod(&y, &v, &x, f);
    mul(&y, &y, &s, f);
    mul(&sp, &sp, &hhh, f);
    sub_mod(&y, &y, &sp, f);
    mul(&z, &p->z, &q->z, f);
    mul(&z, &z, &h, f);
    r->x = x;
    r->y = y;
    r->z = z;
}

static void times(pt *r, const num *k, const pt *p, const mod *f)
{
    pt t, a = *p;
    int i;
    memset(&t, 0, sizeof t);
    for (i = 255; i >= 0; i--) {
        dbl(&t, &t, f);
        if (k->w[i / 64] >> (i % 64) & 1)
            add(&t, &t, &a, f);
    }
    *r = t;
}

/* the plain x and y; 0: at infinity */
static int affine(num *x, num *y, const pt *p, const mod *f)
{
    num i, ii;
    if (is_zero(&p->z))
        return 0;
    inverse(&i, &p->z, f);
    mul(&ii, &i, &i, f);
    mul(x, &p->x, &ii, f);
    mul(&ii, &ii, &i, f);
    mul(y, &p->y, &ii, f);
    from_mont(x, x, f);
    from_mont(y, y, f);
    return 1;
}

static void point(pt *p, const num *x, const num *y, const mod *f)
{
    to_mont(&p->x, x, f);
    to_mont(&p->y, y, f);
    p->z = f->one;
}

static int on_curve(const pt *p, const mod *f)              /* y^2 = x^3 - 3x + b (its z is 1) */
{
    num l, r, t;
    mul(&l, &p->y, &p->y, f);
    mul(&r, &p->x, &p->x, f);
    mul(&r, &r, &p->x, f);
    sub_mod(&r, &r, &p->x, f);
    sub_mod(&r, &r, &p->x, f);
    sub_mod(&r, &r, &p->x, f);
    to_mont(&t, &B, f);
    add_mod(&r, &r, &t, f);
    return same(&l, &r);
}

static int good(const num *k) { return !is_zero(k) && less(k, &N); }

int rb_p256_public(const uint8_t key[32], uint8_t pub[64])
{
    mod f;
    num d, x, y;
    pt g, q;
    from_bytes(&d, key);
    if (!good(&d))
        return 0;
    mod_init(&f, &P);
    point(&g, &GX, &GY, &f);
    times(&q, &d, &g, &f);
    if (!affine(&x, &y, &q, &f))
        return 0;
    to_bytes(pub, &x);
    to_bytes(pub + 32, &y);
    return 1;
}

int rb_p256_verify(const uint8_t pub[64], const uint8_t hash[32], const uint8_t rs[64])
{
    mod f, o;
    num x, y, r, s, z, u, v;
    pt q, g, a, b;
    mod_init(&f, &P);
    mod_init(&o, &N);
    from_bytes(&x, pub);
    from_bytes(&y, pub + 32);
    from_bytes(&r, rs);
    from_bytes(&s, rs + 32);
    from_bytes(&z, hash);
    if (!less(&x, &P) || !less(&y, &P) || !good(&r) || !good(&s))
        return 0;
    point(&q, &x, &y, &f);
    if (!on_curve(&q, &f))
        return 0;
    if (!less(&z, &N))
        sub_raw(&z, &z, &N);
    to_mont(&s, &s, &o);
    inverse(&s, &s, &o);
    mul(&u, &z, &s, &o);                                    /* (one side in Montgomery's form: the product is plain) */
    mul(&v, &r, &s, &o);
    point(&g, &GX, &GY, &f);
    times(&a, &u, &g, &f);
    times(&b, &v, &q, &f);
    add(&a, &a, &b, &f);
    if (!affine(&x, &y, &a, &f))
        return 0;
    if (!less(&x, &N))
        sub_raw(&x, &x, &N);
    return same(&x, &r);
}

int rb_p256_sign(const uint8_t key[32], const uint8_t hash[32], uint8_t rs[64])
{
    static const uint8_t tag[2] = { 0, 1 };
    mod f, o;
    num d, z, k, r, s, t, y;
    pt g, q;
    uint8_t kk[32], v[33], seed[64], pub[64];
    from_bytes(&d, key);
    if (!good(&d) || !rb_p256_public(key, pub))
        return 0;
    mod_init(&f, &P);
    mod_init(&o, &N);
    from_bytes(&z, hash);
    if (!less(&z, &N))
        sub_raw(&z, &z, &N);
    /* RFC 6979, 3.2 */
    memcpy(seed, key, 32);
    to_bytes(seed + 32, &z);
    memset(kk, 0, sizeof kk);
    memset(v, 1, sizeof v);
    hmac(kk, v, 32, &tag[0], 1, seed, 64, kk);
    hmac(kk, v, 32, NULL, 0, NULL, 0, v);
    hmac(kk, v, 32, &tag[1], 1, seed, 64, kk);
    hmac(kk, v, 32, NULL, 0, NULL, 0, v);
    for (;;) {
        hmac(kk, v, 32, NULL, 0, NULL, 0, v);
        from_bytes(&k, v);
        if (good(&k)) {
            point(&g, &GX, &GY, &f);
            times(&q, &k, &g, &f);
            if (affine(&r, &y, &q, &f)) {
                if (!less(&r, &N))
                    sub_raw(&r, &r, &N);
                if (!is_zero(&r)) {
                    to_mont(&t, &d, &o);
                    mul(&s, &r, &t, &o);                    /* r d */
                    add_mod(&s, &s, &z, &o);
                    to_mont(&k, &k, &o);
                    inverse(&k, &k, &o);
                    mul(&s, &s, &k, &o);                    /* (z + r d) / k */
                    if (!is_zero(&s))
                        break;
                }
            }
        }
        hmac(kk, v, 32, &tag[0], 1, NULL, 0, kk);
        hmac(kk, v, 32, NULL, 0, NULL, 0, v);
    }
    to_bytes(rs, &r);
    to_bytes(rs + 32, &s);
    return rb_p256_verify(pub, hash, rs);
}
