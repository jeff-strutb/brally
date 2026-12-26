/* net_sock.c: datagrams to other machines on the local network, and to phones nearby.
 *
 * The program has a socket of its own, from which it sends everything, so the address a packet comes
 * from is the address its sender is reached at. A second socket hears what is sent to everybody, by
 * multicast and by broadcast, on a port that all programs of a machine share. Several programs on one
 * machine also find each other over the loopback, for which their own sockets take one of a few known
 * ports: that needs no network at all.
 *
 * Phones also reach each other with no network at all, by Bluetooth or directly by Wi-Fi (near.c). Such a link has
 * an address like any other machine: its number, which as an IPv4 address would be in 0.0.0.0/8, where no machine is,
 * and port 0.
 *
 * Datagrams may be lost, come twice or in another order. Everything above that, who plays with whom and
 * what they tell each other, is in net_session.c and net_input.c.
 *
 * RM_NETLAG="ms jitter loss" makes the network a bad one, to try the game on: every packet that leaves
 * waits ms and up to jitter more, and loss of a hundred never arrive. RM_NEAR=only sends nothing over the network, only
 * over the links between phones. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "host.h"
#include "net_sock.h"

#define RM_NET_GROUP   0xEFFF5447u         /* 239.255.84.71 */
#define RM_NET_PORT    47720
#define NEAR_PORTS  8                   /* RM_NET_PORT + 1 .. + 8: the programs' own sockets */

typedef struct Held {                   /* a packet that RM_NETLAG keeps back */
    uint64_t  at;                       /* 0: free */
    RmNetAddr to;
    int       len;
    uint8_t   data[RM_NET_MAX_DATA];
} Held;
enum { HELD = 512 };

static rm_udp *s_own, *s_all;
static uint16_t   s_base = RM_NET_PORT;
static int        s_host, s_near_only;
static int        s_lag, s_jitter, s_loss;
static Held      *s_held;

uint64_t rm_sock_id(void)
{
    static uint64_t id;
    uint64_t x;
    if (id)
        return id;
    /* (from the machine itself: two copies started alike must differ too) */
    x = host_ticks_ns() ^ (uint64_t)time(NULL) << 32 ^ (uint64_t)(uintptr_t)&x ^
        (uint64_t)(uintptr_t)&rm_sock_id << 16;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    id = (x ^ x >> 31) | 1u;
    return id;
}

double rm_sock_ms(void) { return (double)host_ticks_ns() / 1e6; }

#if RM_NET_PHONE
_Static_assert((int)RM_NEAR_MAX >= (int)RM_NET_MAX_DATA, "a packet fits a link");
int rm_net_has_near(void) { return 1; }
static void near_set(int mode) { rm_near_set(mode); }
#else
enum { RM_NEAR_OFF, RM_NEAR_HOST, RM_NEAR_SEARCH, RM_NEAR_KEEP };
int rm_net_has_near(void) { return 0; }
static void near_set(int mode) { (void)mode; }
#endif

void rm_sock_settled(int on)
{
    if (s_own && !s_host)
        near_set(on ? RM_NEAR_KEEP : RM_NEAR_SEARCH);
}

int rm_sock_open(int host)
{
    const char *e = getenv("RM_NETPORT");
    if (s_own)
        return 0;
    if (e && atoi(e) > 0 && atoi(e) < 65535 - NEAR_PORTS)
        s_base = (uint16_t)atoi(e);
    for (int i = 1; i <= NEAR_PORTS && !s_own; i++)
        s_own = rm_udp_open((uint16_t)(s_base + i), 0);
    if (!s_own)
        s_own = rm_udp_open(0, 0);
    if (!s_own)
        return -1;
    s_all = rm_udp_open(s_base, RM_NET_GROUP);
    if ((e = getenv("RM_NETLAG")) != NULL && sscanf(e, "%d %d %d", &s_lag, &s_jitter, &s_loss) >= 1)
        s_held = calloc(HELD, sizeof *s_held);
    s_near_only = (e = getenv("RM_NEAR")) != NULL && !strcmp(e, "only");
    s_host = host;
    near_set(host ? RM_NEAR_HOST : RM_NEAR_SEARCH);
    return 0;
}

static int send_now(const RmNetAddr *to, const void *data, int len)
{
#if RM_NET_PHONE
    if (to->ip >> 24 == 0)
        return rm_near_send(to->ip, data, len);
#endif
    return s_near_only ? -1 : rm_udp_send(s_own, to, data, len);
}

/* What RM_NETLAG kept back and is due now. */
static void send_held(void)
{
    uint64_t now = host_ticks_ns();
    for (int i = 0; s_held && i < HELD; i++)
        if (s_held[i].at && s_held[i].at <= now) {
            send_now(&s_held[i].to, s_held[i].data, s_held[i].len);
            s_held[i].at = 0;
        }
}

void rm_sock_close(void)
{
    if (!s_own)
        return;
    rm_udp_close(s_own);
    if (s_all)
        rm_udp_close(s_all);
    s_own = s_all = NULL;
    free(s_held);
    s_held = NULL;
    near_set(RM_NEAR_OFF);
}

int rm_sock_send(const RmNetAddr *to, const void *data, int len)
{
    RmNetAddr a = { to->ip, to->port };
    if (!s_own || len < 0 || len > RM_NET_MAX_DATA || !a.ip)
        return -1;
    if (s_held) {
        if (rand() % 100 < s_loss)
            return 0;
        for (int i = 0; i < HELD; i++)
            if (!s_held[i].at) {
                int ms = s_lag + (s_jitter > 0 ? rand() % (s_jitter + 1) : 0);
                s_held[i].at = host_ticks_ns() + (uint64_t)ms * 1000000u + 1;
                s_held[i].to = a;
                s_held[i].len = len;
                memcpy(s_held[i].data, data, (size_t)len);
                return 0;
            }
    }
    return send_now(&a, data, len) == len ? 0 : -1;
}

void rm_sock_send_all(const void *data, int len)
{
    RmNetAddr a = { RM_NET_GROUP, s_base };
    if (!s_own || len < 0 || len > RM_NET_MAX_DATA)
        return;
    send_now(&a, data, len);
    a.ip = 0xFFFFFFFFu;
    send_now(&a, data, len);
    a.ip = 0x7F000001u;
    for (int i = 1; i <= NEAR_PORTS; i++) {
        a.port = (uint16_t)(s_base + i);
        if (a.port != rm_udp_port(s_own))
            send_now(&a, data, len);
    }
#if RM_NET_PHONE
    rm_near_send(RM_NEAR_ALL, data, len);
#endif
}

int rm_sock_recv(RmNetAddr *from, void *data, int cap)
{
    RmNetAddr a;
    int n = -1;
    if (s_own)
        n = rm_udp_recv(s_own, &a, data, cap);
    if (n < 0 && s_all)
        n = rm_udp_recv(s_all, &a, data, cap);
#if RM_NET_PHONE
    if (n < 0 && s_own) {
        a.port = 0;
        n = rm_near_recv(&a.ip, data, cap);
    }
#endif
    if (n >= 0) {
        from->ip = a.ip;
        from->port = a.port;
    }
    return n;
}

void rm_sock_poll(void)
{
    if (s_own)
        send_held();
}
