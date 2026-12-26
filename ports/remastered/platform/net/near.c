/* near.c: datagrams between phones that are near each other, with no network between them: over Bluetooth, and between
 * Apple's devices over Wi-Fi.
 *
 * What Bluetooth gives is a stream that loses nothing: something held up holds up all that is behind it. The game
 * wants the opposite, the newest at once and the old not at all, since each of its packets says again whatever is not
 * known to have arrived. So only a few packets wait for a link here, and when there are more the oldest goes. The
 * large ones, a race's whole state in pieces, are let in one by one, so that the controls never wait behind them. */
#include <string.h>

#include "near.h"

enum {
    LINKS = 16,                 /* two to each phone, one of a kind */
    WIFI = 0x800000,            /* in the number of a link by Wi-Fi: rm_sock_rank */
    OUT = 6,                    /* packets that wait for a link: a tenth of a second of a race */
    IN = 64,
    LARGE = 600,                /* by Bluetooth, from this size on a packet has to wait for room */
    LARGE_MS = 50,              /* and for this long after the last such one: 24 KB/s, which leaves room for the controls */
    SILENCE_MS = 10000          /* the other side always has something to say, unless it plays elsewhere */
};

typedef struct Packet {
    int len, link;
    uint8_t data[RM_NEAR_MAX];
} Packet;

typedef struct Link {
    int id;                     /* 0: free */
    int first, count;           /* of out */
    int have;                   /* bytes of part */
    uint64_t heard, large;      /* when something came, when something large was let in */
    Packet out[OUT];
    uint8_t part[NEAR_FRAME];   /* a frame that is still coming in */
} Link;

static host_mutex *s_lock;
static host_cond *s_news;
static Link s_link[LINKS];
static Packet s_in[IN];
static unsigned s_taken, s_put;
static int s_links;             /* there have been: a number is not given twice */
static int s_mode;

static uint64_t ms(void) { return host_ticks_ns() / 1000000u; }

/* with the lock held */
static Link *find(int id)
{
    for (int i = 0; id && i < LINKS; i++)
        if (s_link[i].id == id)
            return &s_link[i];
    return NULL;
}

/* ---- for the system's half ---- */
int near_link_up(int kind)
{
    int id = 0;

    host_mutex_lock(s_lock);
    for (int i = 0; i < LINKS && !id; i++)
        if (!s_link[i].id) {
            s_links = s_links % (WIFI - 1) + 1;
            id = s_link[i].id = s_links | (kind == NEAR_WIFI ? WIFI : 0);
            s_link[i].first = s_link[i].count = s_link[i].have = 0;
            s_link[i].heard = ms();
            s_link[i].large = 0;
        }
    host_mutex_unlock(s_lock);
    return id;
}

void near_link_down(int link)
{
    Link *l;

    host_mutex_lock(s_lock);
    if ((l = find(link)) != NULL)
        l->id = 0;
    host_cond_broadcast(s_news);
    host_mutex_unlock(s_lock);
}

/* with the lock held */
static void take(int link, const uint8_t *p, int n)
{
    Packet *q = &s_in[s_put++ % IN];

    if (s_put - s_taken > IN)
        s_taken++;                      /* (nobody asks for them, or too seldom) */
    q->len = n;
    q->link = link;
    memcpy(q->data, p, (size_t)n);
}

void near_packet_in(int link, const uint8_t *p, int n)
{
    Link *l;

    host_mutex_lock(s_lock);
    l = find(link);
    if (l && n > 0 && n <= RM_NEAR_MAX) {
        l->heard = ms();
        take(link, p, n);
    }
    host_mutex_unlock(s_lock);
}

int near_link_in(int link, const uint8_t *p, int n)
{
    int ok;
    Link *l;

    host_mutex_lock(s_lock);
    l = find(link);
    ok = l != NULL;
    if (l)
        l->heard = ms();
    while (ok && n > 0) {
        int len, want = 2, k;

        if (l->have >= 2) {
            len = l->part[0] | l->part[1] << 8;
            want = 2 + len;
        }
        k = want - l->have < n ? want - l->have : n;
        memcpy(l->part + l->have, p, (size_t)k);
        l->have += k;
        p += k;
        n -= k;
        if (l->have < 2)
            break;
        len = l->part[0] | l->part[1] << 8;
        if (len < 1 || len > RM_NEAR_MAX) {
            ok = 0;
        } else if (l->have == 2 + len) {
            take(link, l->part + 2, len);
            l->have = 0;
        }
    }
    host_mutex_unlock(s_lock);
    return ok;
}

int near_link_out(int link, uint8_t *p, uint32_t wait_ms)
{
    int n = 0;
    Link *l;

    host_mutex_lock(s_lock);
    l = find(link);
    if (l && !l->count && wait_ms) {
        host_cond_wait(s_news, s_lock, wait_ms);
        l = find(link);                 /* (0 also when the news were another link's: it asks again) */
    }
    if (!l) {
        n = -1;
    } else if (l->count) {
        const Packet *q = &l->out[l->first];

        p[0] = (uint8_t)q->len;
        p[1] = (uint8_t)(q->len >> 8);
        memcpy(p + 2, q->data, (size_t)q->len);
        n = q->len + 2;
        l->first = (l->first + 1) % OUT;
        l->count--;
    }
    host_mutex_unlock(s_lock);
    return n;
}

/* ---- for the game ---- */
void rm_near_set(int mode)
{
    if (!s_lock) {
        if (mode == RM_NEAR_OFF)
            return;
        s_lock = host_mutex_new();
        s_news = host_cond_new();
    }
    if (mode == s_mode)
        return;
    if (s_mode == RM_NEAR_OFF) {
        host_mutex_lock(s_lock);
        s_taken = s_put;                /* what was meant for the last game */
        host_mutex_unlock(s_lock);
    }
    s_mode = mode;
    near_sys_set(mode, !rm_udp_neighbours());
}

/* with the lock held */
static int put(Link *l, const void *p, int n)
{
    Packet *q;

    if (n >= LARGE && !(l->id & WIFI)) {
        if (l->count > 2 || ms() - l->large < LARGE_MS)
            return -1;
        l->large = ms();
    }
    if (l->count == OUT) {
        l->first = (l->first + 1) % OUT;
        l->count--;
    }
    q = &l->out[(l->first + l->count++) % OUT];
    q->len = n;
    memcpy(q->data, p, (size_t)n);
    return n;
}

int rm_near_send(uint32_t to, const void *p, int n)
{
    int id[LINKS], ids = 0, sent = -1;

    if (!s_lock || n < 1 || n > RM_NEAR_MAX)
        return -1;
    host_mutex_lock(s_lock);
    for (int i = 0; i < LINKS; i++)
        if (s_link[i].id && (to == RM_NEAR_ALL || (uint32_t)s_link[i].id == to) && put(&s_link[i], p, n) == n) {
            id[ids++] = s_link[i].id;
            sent = n;
        }
    if (ids)
        host_cond_broadcast(s_news);
    host_mutex_unlock(s_lock);
    for (int i = 0; i < ids; i++)
        near_sys_wake(id[i]);
    return sent;
}

int rm_near_recv(uint32_t *from, void *p, int cap)
{
    int n = -1, silent[LINKS], count = 0;
    uint64_t now = ms();

    if (!s_lock)
        return -1;
    host_mutex_lock(s_lock);
    if (s_taken != s_put) {
        const Packet *q = &s_in[s_taken++ % IN];

        n = q->len < cap ? q->len : cap;
        memcpy(p, q->data, (size_t)n);
        *from = (uint32_t)q->link;
    } else {
        for (int i = 0; i < LINKS; i++)
            if (s_link[i].id && now > s_link[i].heard + SILENCE_MS) {
                silent[count++] = s_link[i].id;
                s_link[i].heard = now;          /* (said once) */
            }
    }
    host_mutex_unlock(s_lock);
    for (int i = 0; i < count; i++)
        near_sys_drop(silent[i]);
    return n;
}
