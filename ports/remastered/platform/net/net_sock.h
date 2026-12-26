/* net_sock.h: datagrams to other machines on the local network, and to phones nearby (net_sock.c), and what that is
 * made of: a UDP socket (udp_posix.c, udp_win32.c) and the links between phones (near.c).  Datagrams may be lost, come
 * twice or in another order.  What is said with them is in net_session.c. */
#ifndef RM_NET_SOCK_H
#define RM_NET_SOCK_H

#include <stdint.h>

#include "rm_net.h"

/* 1: an iPhone or iPad, which also plays with those nearby without a network */
#ifdef __APPLE__
#include <TargetConditionals.h>
#define RM_NET_PHONE TARGET_OS_IPHONE
#else
#define RM_NET_PHONE 0
#endif

enum { RM_NET_MAX_DATA = 1400 };

/* The better of two ways to a machine is the higher one: 2 a network, 1 Wi-Fi without one, 0 Bluetooth. */
static inline int rm_sock_rank(const RmNetAddr *a) { return a->ip >> 24 ? 2 : (int)(a->ip >> 23); }

/* host: this machine has a game that others may find; else it looks for one.  0, or -1: there is no network to use */
int  rm_sock_open(int host);
void rm_sock_close(void);
int  rm_sock_send(const RmNetAddr *to, const void *data, int len);  /* 0, or -1: not now */
/* To every machine nearby, and to the other programs on this one.  An iPhone may not, and sends to each of the
   nearest 254 addresses instead: at most about once a second. */
void rm_sock_send_all(const void *data, int len);
int  rm_sock_recv(RmNetAddr *from, void *data, int cap);    /* the size of the next one, or -1: none waits */
void rm_sock_poll(void);
/* A number of this program's own, never 0: two on one machine have different ones. */
uint64_t rm_sock_id(void);
/* Milliseconds of a clock that never stands still, not even while the game is paused. */
double rm_sock_ms(void);
/* A guest's: 1: it has the way to its host that it will use.  Nothing more is searched for nearby, which would take the
   radio's time from the race. */
void rm_sock_settled(int on);

/* ---- a UDP socket: IPv4 ---- */
typedef struct rm_udp rm_udp;
/* on port (0: any free one); group != 0 also joins that multicast group, with the port shared among the programs of
   this machine */
rm_udp  *rm_udp_open(uint16_t port, uint32_t group);
uint16_t rm_udp_port(rm_udp *s);                /* the port it was given */
int      rm_udp_send(rm_udp *s, const RmNetAddr *to, const void *p, int n);
int      rm_udp_recv(rm_udp *s, RmNetAddr *from, void *p, int cap);     /* its size, or -1: none waits */
void     rm_udp_close(rm_udp *s);

#if RM_NET_PHONE
int      rm_udp_neighbours(void);               /* 1: on a network that can have others on it, not only the mobile one */

/* ---- phones near each other, by Bluetooth or directly by Wi-Fi, without a network (near.c) ----
   One is the host and the others look for it: every one in reach is linked to it by itself.  A link carries datagrams
   and has a number, never 0; one by Wi-Fi has bit 23 set. */
enum { RM_NEAR_MAX = 1400, RM_NEAR_ALL = 0 };
enum {
    RM_NEAR_OFF,                        /* the links go too, a moment later */
    RM_NEAR_HOST,                       /* can be found */
    RM_NEAR_SEARCH,                     /* finds hosts and links to them */
    RM_NEAR_KEEP                        /* neither: the links there are stay, and the radio has nothing else to do */
};
/* The first time, the system asks the player for permission.  Without it there is never a link. */
void     rm_near_set(int mode);
/* to a link or to all: n, or -1 when there is none, or no room for a large one now */
int      rm_near_send(uint32_t to, const void *p, int n);
int      rm_near_recv(uint32_t *from, void *p, int cap);        /* its size, or -1: none waits */
#endif

#endif
