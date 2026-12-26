/* apk.c: an Android package finished on the player's machine, with nothing of Android's
 * tools: files are added to the package the builder ships, and it is signed.
 *
 * An .apk is a zip. The files added are stored as they are, each begun on a multiple of 16
 * bytes, so that Android reads them where they lie. The signature is APK Signature Scheme v2
 * (Android 7 and later; the game needs 8): a block between the zip's files and its
 * directory, over SHA-256 of all the rest in pieces of 1 MB, by ECDSA over P-256. The files
 * are several hundred MB: they are read, hashed and written a piece at a time.
 *
 * Android takes a newer build over an older one, and keeps its saves, only when both are
 * signed with the same certificate. So the key and its certificate are made once and kept in
 * the user's folder (rb_android_key_path) as PEM, which Android's own tools and OpenSSL
 * read too. A key file that cannot be read is an error, never replaced. */
#include <stdlib.h>
#include <string.h>
#include "rb_int.h"

/* ---- growing buffers -------------------------------------------------------------------- */
typedef struct buf { uint8_t *p; size_t n, cap; int bad; } buf;

static void put(buf *b, const void *p, size_t n)
{
    if (b->bad)
        return;
    if (b->n + n > b->cap) {
        size_t c = b->cap ? b->cap : 256;
        uint8_t *q;
        while (c < b->n + n)
            c *= 2;
        if (!(q = realloc(b->p, c))) {
            b->bad = 1;
            return;
        }
        b->p = q;
        b->cap = c;
    }
    if (n) {
        if (p)
            memcpy(b->p + b->n, p, n);
        else
            memset(b->p + b->n, 0, n);
    }
    b->n += n;
}

static void put_le(buf *b, uint64_t v, int bytes)
{
    uint8_t t[8];
    int i;
    for (i = 0; i < bytes; i++)
        t[i] = (uint8_t)(v >> (8 * i));
    put(b, t, (size_t)bytes);
}

/* the scheme's way: the length (32 bits), then the bytes; the inner buffer is done with */
static void put_sized(buf *b, buf *in)
{
    put_le(b, in->n, 4);
    put(b, in->p, in->n);
    b->bad |= in->bad;
    free(in->p);
    memset(in, 0, sizeof *in);
}

static uint32_t le(const uint8_t *p, int bytes)
{
    uint32_t v = 0;
    while (bytes--)
        v = v << 8 | p[bytes];
    return v;
}

static void set_le32(uint8_t *p, uint32_t v)
{
    int i;
    for (i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

/* ---- DER ----------------------------------------------------------------------------------- */
static void der(buf *b, int tag, const void *p, size_t n)
{
    uint8_t h[4] = { (uint8_t)tag };
    int k = 1;
    if (n > 255) {
        h[k++] = 0x82;
        h[k++] = (uint8_t)(n >> 8);
    } else if (n > 127) {
        h[k++] = 0x81;
    }
    h[k++] = (uint8_t)n;
    put(b, h, (size_t)k);
    put(b, p, n);
}

static void der_buf(buf *b, int tag, buf *in)
{
    der(b, tag, in->p, in->n);
    b->bad |= in->bad;
    free(in->p);
    memset(in, 0, sizeof *in);
}

static void der_uint(buf *b, const uint8_t *p, size_t n)     /* a positive INTEGER, big-endian */
{
    uint8_t t[33] = { 0 };
    while (n > 1 && !p[0]) {
        p++;
        n--;
    }
    memcpy(t + 1, p, n);
    der(b, 0x02, p[0] & 0x80 ? t : t + 1, p[0] & 0x80 ? n + 1 : n);
}

/* ECDSA's signature as DER has it */
static int der_signature(buf *b, const uint8_t key[32], const void *p, size_t n)
{
    rb_sha256 s;
    uint8_t h[32], rs[64];
    buf q = { 0 };
    rb_sha256_init(&s);
    rb_sha256_update(&s, p, n);
    rb_sha256_final(&s, h);
    if (!rb_p256_sign(key, h, rs))
        return 0;
    der_uint(&q, rs, 32);
    der_uint(&q, rs + 32, 32);
    der_buf(b, 0x30, &q);
    return 1;
}

/* ---- the key and its certificate ------------------------------------------------------------- */
#define KEY_AT 36                                           /* the private key in its PKCS #8 record */
#define PUB_AT 73                                           /* the public one: x, y */
static const uint8_t KEY_HEAD[KEY_AT] = {
    0x30, 0x81, 0x87, 0x02, 0x01, 0x00, 0x30, 0x13, 0x06, 0x07, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x02, 0x01, 0x06,
    0x08, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x03, 0x01, 0x07, 0x04, 0x6D, 0x30, 0x6B, 0x02, 0x01, 0x01, 0x04, 0x20,
};
static const uint8_t KEY_MID[] = { 0xA1, 0x44, 0x03, 0x42, 0x00 };
/* a public key's record (SubjectPublicKeyInfo) before x and y */
static const uint8_t PUB_HEAD[27] = {
    0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x02, 0x01, 0x06, 0x08, 0x2A, 0x86, 0x48,
    0xCE, 0x3D, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00, 0x04,
};
static const uint8_t ALG[] = { 0x30, 0x0A, 0x06, 0x08, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x04, 0x03, 0x02 };   /* ecdsa-with-SHA256 */
static const uint8_t OID_CN[] = { 0x06, 0x03, 0x55, 0x04, 0x03 };

typedef struct ident { uint8_t key[32], pub[64]; buf cert; } ident;

static int make_cert(ident *id)
{
    buf tbs = { 0 }, body = { 0 }, t = { 0 }, name = { 0 }, set = { 0 }, spki = { 0 }, sig = { 0 };
    uint8_t serial[8];
    int ok;
    if (!rb_random(serial, sizeof serial))
        return 0;
    serial[0] = (serial[0] & 0x7F) | 0x40;
    der_uint(&body, serial, sizeof serial);
    put(&body, ALG, sizeof ALG);
    put(&t, OID_CN, sizeof OID_CN);
    der(&t, 0x0C, RB_PRODUCT, strlen(RB_PRODUCT));
    der_buf(&set, 0x30, &t);
    der_buf(&t, 0x31, &set);
    der_buf(&name, 0x30, &t);
    put(&body, name.p, name.n);                             /* who made it out, */
    der(&t, 0x17, "250101000000Z", 13);
    der(&t, 0x18, "20991231235959Z", 15);
    der_buf(&body, 0x30, &t);
    put(&body, name.p, name.n);                             /* and for whom: the same */
    put(&spki, PUB_HEAD, sizeof PUB_HEAD);
    put(&spki, id->pub, 64);
    put(&body, spki.p, spki.n);
    der_buf(&tbs, 0x30, &body);
    ok = !tbs.bad && !name.bad && !spki.bad;
    if (ok) {
        put(&sig, "", 1);
        ok = der_signature(&sig, id->key, tbs.p, tbs.n);
        put(&t, tbs.p, tbs.n);
        put(&t, ALG, sizeof ALG);
        der(&t, 0x03, sig.p, sig.n);
        der_buf(&id->cert, 0x30, &t);
        ok = ok && !sig.bad && !id->cert.bad;
    }
    free(tbs.p);
    free(name.p);
    free(spki.p);
    free(sig.p);
    return ok;
}

static void pem_put(buf *b, const char *what, const uint8_t *p, size_t n)
{
    static const char c[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char line[80];
    size_t i;
    put(b, line, (size_t)snprintf(line, sizeof line, "-----BEGIN %s-----\n", what));
    for (i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16 | (i + 1 < n ? (uint32_t)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        char q[4] = { c[v >> 18], c[v >> 12 & 63], i + 1 < n ? c[v >> 6 & 63] : '=', i + 2 < n ? c[v & 63] : '=' };
        put(b, q, 4);
        if (i / 3 % 16 == 15 || i + 3 >= n)
            put(b, "\n", 1);
    }
    put(b, line, (size_t)snprintf(line, sizeof line, "-----END %s-----\n", what));
}

static int pem_get(const char *text, const char *what, buf *out)
{
    char head[64], tail[64];
    const char *p, *e;
    uint32_t v = 0;
    int bits = 0;
    snprintf(head, sizeof head, "-----BEGIN %s-----", what);
    snprintf(tail, sizeof tail, "-----END %s-----", what);
    if (!(p = strstr(text, head)) || !(e = strstr(p, tail)))
        return 0;
    for (p += strlen(head); p < e; p++) {
        int d = *p >= 'A' && *p <= 'Z' ? *p - 'A' : *p >= 'a' && *p <= 'z' ? *p - 'a' + 26
              : *p >= '0' && *p <= '9' ? *p - '0' + 52 : *p == '+' ? 62 : *p == '/' ? 63 : -1;
        if (d < 0) {
            if (*p == '=' || *p == '\n' || *p == '\r' || *p == ' ')
                continue;
            return 0;
        }
        v = v << 6 | (uint32_t)d;
        if ((bits += 6) >= 8) {
            uint8_t o = (uint8_t)(v >> (bits -= 8));
            put(out, &o, 1);
        }
    }
    return !out->bad && out->n > 0;
}

void rb_android_key_path(char *out, size_t n)
{
    const char *e = getenv("RB_ANDROID_KEY");
    char dir[2048];
    if (e && e[0]) {
        snprintf(out, n, "%s", e);
        return;
    }
    rb_user_dir(dir, sizeof dir);
    rb_join(out, n, dir, "android-signing-key.pem");
}

static int read_ident(const char *path, ident *id)
{
    size_t n, i;
    char *raw = rb_read_file(path, &n), *text = raw ? malloc(n + 1) : NULL;
    buf k = { 0 };
    int ok = 0;
    if (text) {
        memcpy(text, raw, n);
        text[n] = 0;
        ok = pem_get(text, "PRIVATE KEY", &k) && k.n == PUB_AT + 1 + 64 && !memcmp(k.p, KEY_HEAD, KEY_AT) &&
             !memcmp(k.p + KEY_AT + 32, KEY_MID, sizeof KEY_MID) && pem_get(text, "CERTIFICATE", &id->cert);
    }
    if (ok) {
        memcpy(id->key, k.p + KEY_AT, 32);
        ok = rb_p256_public(id->key, id->pub) && !memcmp(id->pub, k.p + PUB_AT + 1, 64);
    }
    if (ok) {                                               /* and the certificate is this key's */
        for (ok = 0, i = 0; !ok && i + 64 <= id->cert.n; i++)
            ok = !memcmp(id->cert.p + i, id->pub, 64);
    }
    free(k.p);
    free(text);
    free(raw);
    return ok;
}

static int get_ident(ident *id, char *err, size_t errlen)
{
    char path[2048], dir[2048];
    buf k = { 0 }, text = { 0 };
    int ok;
    memset(id, 0, sizeof *id);
    rb_android_key_path(path, sizeof path);
    if (rb_exists(path)) {
        if (read_ident(path, id))
            return 1;
        rb_err(err, errlen, "the key your Android builds are signed with cannot be read: %s. Put back a good copy of it. (Without "
               "one, move the file away and a new key is made; Android then asks you to remove the installed game, and its "
               "saves with it, before it takes the new build.)", path);
        return 0;
    }
    do {
        if (!rb_random(id->key, sizeof id->key)) {
            rb_err(err, errlen, "the system gave no random numbers to make a signing key from");
            return 0;
        }
    } while (!rb_p256_public(id->key, id->pub));
    if (!make_cert(id)) {
        rb_err(err, errlen, "cannot make a certificate for the Android build");
        return 0;
    }
    put(&k, KEY_HEAD, sizeof KEY_HEAD);
    put(&k, id->key, 32);
    put(&k, KEY_MID, sizeof KEY_MID);
    put(&k, "\4", 1);
    put(&k, id->pub, 64);
    pem_put(&text, "PRIVATE KEY", k.p, k.n);
    pem_put(&text, "CERTIFICATE", id->cert.p, id->cert.n);
    rb_dirname(dir, sizeof dir, path);
    ok = !k.bad && !text.bad && rb_mkdirs(dir) && rb_write_private(path, text.p, text.n);
    free(k.p);
    free(text.p);
    if (!ok)
        rb_err(err, errlen, "cannot keep the key your Android builds are signed with at %s", path);
    return ok;
}

/* ---- the zip ------------------------------------------------------------------------------------ */
static uint32_t crc_more(uint32_t c, const uint8_t *p, size_t n)
{
    static uint32_t t[256];
    uint32_t i, v;
    int k;
    if (!t[255])
        for (i = 0; i < 256; i++) {
            for (v = i, k = 0; k < 8; k++)
                v = v & 1 ? 0xEDB88320u ^ v >> 1 : v >> 1;
            t[i] = v;
        }
    for (; n; n--)
        c = t[(c ^ *p++) & 255] ^ c >> 8;
    return c;
}

#define EOCD 22
#define ALIGN 16
#define PIECE ((size_t)1 << 20)
#define ECDSA_SHA256 0x0201

/* the directory of a zip without a comment: where it begins, its size, how many files */
static int directory(const uint8_t *z, size_t n, uint32_t *at, uint32_t *size, uint32_t *files)
{
    const uint8_t *e = z + n - EOCD;
    if (n < EOCD || le(e, 4) != 0x06054B50u || le(e + 20, 2))
        return 0;
    *files = le(e + 10, 2);
    *size = le(e + 12, 4);
    *at = le(e + 16, 4);
    return (uint64_t)*at + *size <= n - EOCD;
}

/* The package as it is written: its bytes go to the file and, gathered into pieces of 1 MB, each
 * piece's digest to `digests`, as the signature wants them */
typedef struct out {
    FILE *f;
    uint64_t n;                                             /* written so far */
    uint8_t *piece;
    size_t have;
    buf digests;
    uint32_t count;
    int bad;
} out;

/* the end of a part (files, directory, end record): each begins a piece of its own */
static void out_part(out *o)
{
    uint8_t h[5] = { 0xA5 }, d[32];
    rb_sha256 s;
    if (!o->have)
        return;
    set_le32(h + 1, (uint32_t)o->have);
    rb_sha256_init(&s);
    rb_sha256_update(&s, h, 5);
    rb_sha256_update(&s, o->piece, o->have);
    rb_sha256_final(&s, d);
    put(&o->digests, d, 32);
    o->count++;
    o->have = 0;
}

static void out_hash(out *o, const uint8_t *p, size_t n)
{
    while (n) {
        size_t k = PIECE - o->have < n ? PIECE - o->have : n;
        memcpy(o->piece + o->have, p, k);
        o->have += k;
        p += k;
        n -= k;
        if (o->have == PIECE)
            out_part(o);
    }
}

static void out_put(out *o, const void *p, size_t n)
{
    if (n && fwrite(p, 1, n, o->f) != n)
        o->bad = 1;
    out_hash(o, p, n);
    o->n += n;
}

/* a file into the package as it is; 0: it cannot be read, or the package is to stop */
static int add_file(out *o, buf *dir, const rb_asset *a, uint8_t *b, volatile int *cancel)
{
    FILE *f = rb_fopen(a->path, "rb");
    uint32_t crc = ~0u, at = (uint32_t)o->n, nl = (uint32_t)strlen(a->name);
    uint32_t pad = (ALIGN - (at + 30 + nl + 6) % ALIGN) % ALIGN;
    uint64_t size = 0, copied = 0;
    size_t n;
    buf head = { 0 };
    int k;
    if (!f)
        return 0;
    while ((n = fread(b, 1, PIECE, f)) > 0) {
        crc = crc_more(crc, b, n);
        size += n;
    }
    crc = ~crc;
    if (ferror(f) || size > 0x7FFFFFFFu || !rb_seek(f, 0)) {
        fclose(f);
        return 0;
    }
    for (k = 0; k < 2; k++) {                               /* its header, and its line in the directory */
        buf *h = k ? dir : &head;
        put_le(h, k ? 0x02014B50u : 0x04034B50u, 4);
        if (k)
            put_le(h, 10, 2);
        put_le(h, 10, 2);
        put_le(h, 0, 4);                                    /* stored */
        put_le(h, 0x02210821u, 4);                          /* (the time Android's tools give every file) */
        put_le(h, crc, 4);
        put_le(h, size, 4);
        put_le(h, size, 4);
        put_le(h, nl, 2);
        put_le(h, k ? 0 : 6 + pad, 2);
        if (k) {
            put(h, NULL, 10);
            put_le(h, at, 4);
        }
        put(h, a->name, nl);
        if (!k) {                                           /* Android's own field for the place it is put at */
            put_le(h, 0xD935, 2);
            put_le(h, 2 + pad, 2);
            put_le(h, ALIGN, 2);
            put(h, NULL, pad);
        }
    }
    o->bad |= head.bad;
    if (!head.bad)
        out_put(o, head.p, head.n);
    free(head.p);
    while (!o->bad && !(cancel && *cancel) && (n = fread(b, 1, PIECE, f)) > 0) {
        out_put(o, b, n);
        copied += n;
    }
    fclose(f);
    return o->bad || (cancel && *cancel) || copied == size;
}

/* ---- the signature -------------------------------------------------------------------------------- */
/* files, directory and end record (which names the place the block will be at) signed, by the digests
 * of their pieces: the block */
static int signing_block(buf *block, const ident *id, const buf *pieces, uint32_t count)
{
    buf one = { 0 }, list = { 0 }, data = { 0 }, signer = { 0 }, v2 = { 0 }, sig = { 0 }, pub = { 0 };
    uint8_t h[5] = { 0x5A }, d[32];
    uint64_t size;
    rb_sha256 s;
    int ok;
    set_le32(h + 1, count);
    rb_sha256_init(&s);
    rb_sha256_update(&s, h, 5);
    rb_sha256_update(&s, pieces->p, pieces->n);
    rb_sha256_final(&s, d);
    ok = !pieces->bad;
    /* what is signed: the digest, the certificate, no attributes */
    put_le(&one, ECDSA_SHA256, 4);
    put_le(&one, 32, 4);
    put(&one, d, 32);
    put_sized(&list, &one);
    put_sized(&data, &list);
    put(&one, id->cert.p, id->cert.n);
    put_sized(&list, &one);
    put_sized(&data, &list);
    put_le(&data, 0, 4);
    ok = ok && !data.bad && der_signature(&sig, id->key, data.p, data.n);
    put_sized(&signer, &data);
    put_le(&one, ECDSA_SHA256, 4);
    put_sized(&one, &sig);
    put_sized(&list, &one);
    put_sized(&signer, &list);
    put(&pub, PUB_HEAD, sizeof PUB_HEAD);
    put(&pub, id->pub, 64);
    put_sized(&signer, &pub);
    put_sized(&list, &signer);
    put_sized(&v2, &list);
    size = 8 + 4 + v2.n + 8 + 16;
    put_le(block, size, 8);
    put_le(block, 4 + v2.n, 8);
    put_le(block, 0x7109871Au, 4);
    put(block, v2.p, v2.n);
    put_le(block, size, 8);
    put(block, "APK Sig Block 42", 16);
    ok = ok && !v2.bad && !block->bad;
    free(v2.p);
    return ok;
}

int rb_apk_make(const char *from, const rb_asset *add, int nadd, const char *to, rb_progress cb, void *cctx, double lo,
                double hi, volatile int *cancel, char *err, size_t errlen)
{
    size_t n = 0;
    uint8_t *base = rb_read_file(from, &n), *b = malloc(PIECE), end[EOCD];
    uint32_t at = 0, size = 0, files = 0;
    uint64_t total = 1, done = 0;
    buf dir = { 0 }, block = { 0 };
    out o;
    ident id;
    int i, ok = 0;
    memset(&id, 0, sizeof id);
    memset(&o, 0, sizeof o);
    if (!base || !directory(base, n, &at, &size, &files)) {
        rb_err(err, errlen, "the builder's Android package is missing or damaged (%s); download the builder again", from);
        goto out;
    }
    if (!get_ident(&id, err, errlen))
        goto out;
    for (i = 0; i < nadd; i++)
        total += rb_file_size(add[i].path);
    if (total + n > 0x7FFFFFFFu || files + (uint32_t)nadd > 0xFFFEu) {
        rb_err(err, errlen, "the game's data is too large for an Android package");
        goto out;
    }
    if (!b || !(o.piece = malloc(PIECE))) {
        rb_err(err, errlen, "out of memory");
        goto out;
    }
    if (!(o.f = rb_fopen(to, "wb"))) {
        rb_err(err, errlen, "cannot write %s", to);
        goto out;
    }
    out_put(&o, base, at);
    put(&dir, base + at, size);
    for (i = 0; i < nadd; i++) {
        if (!add_file(&o, &dir, &add[i], b, cancel)) {
            rb_err(err, errlen, "cannot read %s", add[i].path);
            goto out;
        }
        if (cancel && *cancel) {
            rb_err(err, errlen, "cancelled");
            goto out;
        }
        done += rb_file_size(add[i].path);
        if (cb)
            cb(cctx, lo + (hi - lo) * (double)done / (double)total, NULL);
    }
    out_part(&o);
    if (dir.bad) {
        rb_err(err, errlen, "out of memory");
        goto out;
    }
    out_hash(&o, dir.p, dir.n);
    out_part(&o);
    memcpy(end, base + n - EOCD, EOCD);
    files += (uint32_t)nadd;
    end[8] = end[10] = (uint8_t)files;
    end[9] = end[11] = (uint8_t)(files >> 8);
    set_le32(end + 12, (uint32_t)dir.n);
    set_le32(end + 16, (uint32_t)o.n);
    out_hash(&o, end, EOCD);
    out_part(&o);
    if (!signing_block(&block, &id, &o.digests, o.count)) {
        rb_err(err, errlen, "cannot sign the Android package");
        goto out;
    }
    set_le32(end + 16, (uint32_t)(o.n + block.n));
    ok = !o.bad && fwrite(block.p, 1, block.n, o.f) == block.n && fwrite(dir.p, 1, dir.n, o.f) == dir.n &&
         fwrite(end, 1, EOCD, o.f) == EOCD;
    ok = fclose(o.f) == 0 && ok;
    o.f = NULL;
    if (!ok)
        rb_err(err, errlen, "cannot write %s (is the disk full?)", to);
out:
    if (o.f)
        fclose(o.f);
    if (!ok)
        remove(to);
    free(o.piece);
    free(o.digests.p);
    free(base);
    free(b);
    free(dir.p);
    free(block.p);
    free(id.cert.p);
    return ok;
}

/* (only the directory is read: the package is several hundred MB) */
int rb_apk_has(const char *path, const char *name)
{
    uint64_t n = rb_file_size(path);
    size_t nl = strlen(name);
    uint8_t end[EOCD], *z = NULL;
    uint32_t at = 0, size = 0, files = 0;
    int has = 0;
    FILE *f = n > EOCD ? rb_fopen(path, "rb") : NULL;
    if (f && rb_seek(f, n - EOCD) && fread(end, 1, EOCD, f) == EOCD && le(end, 4) == 0x06054B50u) {
        files = le(end + 10, 2);
        size = le(end + 12, 4);
        if ((uint64_t)le(end + 16, 4) + size + EOCD <= n && rb_seek(f, le(end + 16, 4)) && (z = malloc(size + 1u)) != NULL &&
            fread(z, 1, size, f) == size)
            for (; !has && files-- && (uint64_t)at + 46 <= size && le(z + at, 4) == 0x02014B50u;
                 at += 46 + le(z + at + 28, 2) + le(z + at + 30, 2) + le(z + at + 32, 2))
                has = le(z + at + 28, 2) == nl && (uint64_t)at + 46 + nl <= size && !memcmp(z + at + 46, name, nl);
    }
    if (f)
        fclose(f);
    free(z);
    return has;
}
