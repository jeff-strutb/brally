/* net_int.h: what the two halves of the network play share: net_session.c, who is there and what is raced, and
 * net_input.c, the race's controls. */
#ifndef RM_NET_INT_H
#define RM_NET_INT_H

#include <stdint.h>
#include <string.h>

#include "net_sock.h"
#include "rm_net.h"

#define RM_NET_TICK_MS (1000.0 / 60.0)

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- a packet, written or read from front to back; numbers lie low byte first ---- */
typedef struct Wire {
    uint8_t *p, *end;
    int bad;                    /* read or written past the end: the rest reads as 0 */
} Wire;

static inline uint8_t *wire_take(Wire *w, int n)
{
    uint8_t *p = w->p;
    if (w->bad || w->end - p < n) {
        w->bad = 1;
        return NULL;
    }
    w->p += n;
    return p;
}

static inline void wire_put(Wire *w, uint32_t v, int bytes)
{
    uint8_t *p = wire_take(w, bytes);
    for (int i = 0; p && i < bytes; i++)
        p[i] = (uint8_t)(v >> 8 * i);
}

static inline uint32_t wire_get(Wire *w, int bytes)
{
    const uint8_t *p = wire_take(w, bytes);
    uint32_t v = 0;
    for (int i = 0; p && i < bytes; i++)
        v |= (uint32_t)p[i] << 8 * i;
    return v;
}

static inline void wire_bytes(Wire *w, const void *src, int n)
{
    uint8_t *p = wire_take(w, n);
    if (p)
        memcpy(p, src, (size_t)n);
}

/* The kinds of packet. */
enum {
    PK_QUERY = 1,               /* to everybody: who has a game? */
    PK_HERE,                    /* a host's answer, and its announcement */
    PK_JOIN,                    /* a guest asks for a place */
    PK_REFUSE,                  /* and does not get it; or loses it */
    PK_LOBBY,                   /* the host's: all there is to know. The first is the place that was asked for */
    PK_PLAYER,                  /* a guest's own part of it */
    PK_LEAVE,
    PK_INPUT,                   /* a guest's controls */
    PK_INPUTS,                  /* everybody's, as they count */
    PK_STATE,                   /* a piece of the host's cars */
    PK_SPARE,                   /* by Bluetooth, while another way is used: this one is there too */
};

/* The machine at the other end. The host has one for every guest, a guest only number 0. */
enum { RM_NET_SAMPLES = 32 };
typedef struct Peer {
    RmNetAddr at;
    RmNetAddr spare;            /* Bluetooth, while at is a better way (ip 0: there is none) */
    uint64_t id;
    double heard;               /* when something came last */
    double came, spareCame;     /* and by which way (0: nothing yet) */
    double since;               /* when at was taken */
    double spareSince, spareTold;
    double deaf;                /* until then the other side is taken not to hear what goes to at */
    int wasQuiet;
    uint32_t theirTime;         /* what its clock said then */
    float rtt[RM_NET_SAMPLES];     /* there and back, the last ones measured */
    int rtts;
    uint32_t lobbySeen;
} Peer;
extern Peer g_rm_peer[RM_NET_PLAYERS];

/* Starts a packet for a peer (NULL: for everybody), and sends it. */
Wire net_begin(int type, const Peer *to);
int net_end(Wire *w, const Peer *to);   /* 0, or -1: it did not go out */

float net_rtt_least(const Peer *p);     /* -1: none measured yet */
float net_rtt_jitter(const Peer *p);    /* how much longer some take */

/* net_input.c, for net_session.c */
void net_race_reset(void);              /* before a race */
void net_race_step(void);               /* sends what the others need */
void net_race_packet(int type, Wire *w, int player);
void net_race_free(void);

#endif
