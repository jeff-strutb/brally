/* udp_posix.c: a UDP socket (net_sock.h) on macOS, Linux, Android and the iPhone. */
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net_sock.h"

struct rm_udp { int fd, group; };

#ifdef __ANDROID__
/* (what is sent to a whole network is kept from the phone unless a program asks) */
void host_android_multicast(int on);    /* android/host_android.c */
#else
#define host_android_multicast(on) ((void)(on))
#endif

#if RM_NET_PHONE
int rm_udp_neighbours(void)
{
    struct ifaddrs *list, *i;
    int found = 0;
    if (getifaddrs(&list) != 0)
        return 0;
    for (i = list; i && !found; i = i->ifa_next)
        found = i->ifa_addr && i->ifa_addr->sa_family == AF_INET && i->ifa_flags & IFF_UP &&
                i->ifa_flags & IFF_BROADCAST && !(i->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT));
    freeifaddrs(list);
    return found;
}
#endif


#if !(RM_NET_PHONE)
/* A machine is on several networks, and its default one can be the mobile one, a VPN, or that of its virtual machines:
   what is meant for everybody goes out on each that has neighbours, and a group is joined on each (p NULL). -1: there
   is none. */
static int each_network(int fd, uint32_t group, uint16_t port, const void *p, int n)
{
    struct ifaddrs *list, *i;
    int done = -1;
    if (getifaddrs(&list) != 0)
        return -1;
    for (i = list; i; i = i->ifa_next) {
        const unsigned want = IFF_UP | IFF_BROADCAST;
        struct sockaddr_in a;
        struct ip_mreqn m;
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & want) != want ||
            (i->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT)))
            continue;
        memset(&m, 0, sizeof m);
        m.imr_multiaddr.s_addr = htonl(group);
        m.imr_address = ((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr;
        m.imr_ifindex = (int)if_nametoindex(i->ifa_name);
        if (!p) {
            if (setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof m) == 0)
                done = 0;
            continue;
        }
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        a.sin_addr.s_addr = htonl(group);
        if (group != 0xFFFFFFFFu)
            setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &m, sizeof m);
        else if (i->ifa_broadaddr)
            a.sin_addr = ((struct sockaddr_in *)(void *)i->ifa_broadaddr)->sin_addr;
        if (sendto(fd, p, (size_t)n, MSG_DONTWAIT, (struct sockaddr *)&a, sizeof a) == n)
            done = n;
    }
    freeifaddrs(list);
    return done;
}
#endif

rm_udp *rm_udp_open(uint16_t port, uint32_t group)
{
    struct sockaddr_in a;
    rm_udp *s;
    int fd = socket(AF_INET, SOCK_DGRAM, 0), one = 1;
    if (fd < 0)
        return NULL;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    if (group) {
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#ifdef SO_REUSEPORT
        setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
#endif
    }
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) != 0) {
        close(fd);
        return NULL;
    }
    {
        unsigned char loop = 1, ttl = 1;        /* (the sender's settings, group or not) */
        setsockopt(fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof loop);
        setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);
    }
    if (group) {
        struct ip_mreq m;
        m.imr_multiaddr.s_addr = htonl(group);
        m.imr_interface.s_addr = htonl(INADDR_ANY);
#if !(RM_NET_PHONE)
        if (each_network(fd, group, 0, NULL, 0) < 0)
#endif
        setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof m);
    }
    if (!(s = calloc(1, sizeof *s))) {
        close(fd);
        return NULL;
    }
    s->fd = fd;
    s->group = group != 0;
    if (s->group)
        host_android_multicast(1);
    return s;
}

uint16_t rm_udp_port(rm_udp *s)
{
    struct sockaddr_in a;
    socklen_t n = sizeof a;
    if (getsockname(s->fd, (struct sockaddr *)&a, &n) != 0)
        return 0;
    return ntohs(a.sin_port);
}

#if RM_NET_PHONE
/* iOS lets no app send to everybody, by broadcast or multicast, without a permit that Apple gives out one by one. So
   what is meant for everybody goes to each address of the networks this device is on, at most the 254 nearest of
   each. What others send to everybody does not arrive either: net_sock.c also sends it to those it knows of. */
static int send_to_each(rm_udp *s, uint16_t port, const void *p, int n)
{
    struct ifaddrs *list, *i;
    int sent = -1;
    if (getifaddrs(&list) != 0)
        return -1;
    for (i = list; i; i = i->ifa_next) {
        struct sockaddr_in a;
        uint32_t self, mask, first, last, ip;
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !i->ifa_netmask || !(i->ifa_flags & IFF_UP) ||
            !(i->ifa_flags & IFF_BROADCAST) || (i->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT)))
            continue;                   /* (not the mobile network) */
        self = ntohl(((struct sockaddr_in *)(void *)i->ifa_addr)->sin_addr.s_addr);
        mask = ntohl(((struct sockaddr_in *)(void *)i->ifa_netmask)->sin_addr.s_addr) | 0xFFFFFF00u;
        first = (self & mask) + 1;
        last = (self | ~mask) - 1;
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        for (ip = first; ip <= last && ip >= first; ip++) {
            if (ip == self)
                continue;
            a.sin_addr.s_addr = htonl(ip);
            if (sendto(s->fd, p, (size_t)n, MSG_DONTWAIT, (struct sockaddr *)&a, sizeof a) == n)
                sent = n;
        }
    }
    freeifaddrs(list);
    return sent;
}
#endif

int rm_udp_send(rm_udp *s, const RmNetAddr *to, const void *p, int n)
{
    struct sockaddr_in a;
#if RM_NET_PHONE
    if (to->ip == 0xFFFFFFFFu)
        return send_to_each(s, to->port, p, n);
    if (to->ip >> 28 == 0xE)
        return -1;                      /* a multicast group: the same packet goes out as above */
#else
    if (to->ip == 0xFFFFFFFFu || to->ip >> 28 == 0xE) {
        int k = each_network(s->fd, to->ip, to->port, p, n);
        if (k >= 0)
            return k;
    }
#endif
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(to->port);
    a.sin_addr.s_addr = htonl(to->ip);
    return (int)sendto(s->fd, p, (size_t)n, MSG_DONTWAIT, (struct sockaddr *)&a, sizeof a);
}

int rm_udp_recv(rm_udp *s, RmNetAddr *from, void *p, int cap)
{
    struct sockaddr_in a;
    socklen_t al = sizeof a;
    ssize_t n;
    n = recvfrom(s->fd, p, (size_t)cap, MSG_DONTWAIT, (struct sockaddr *)&a, &al);
    if (n < 0)
        return -1;
    if (from) {
        from->ip = ntohl(a.sin_addr.s_addr);
        from->port = ntohs(a.sin_port);
    }
    return (int)n;
}

void rm_udp_close(rm_udp *s)
{
    if (s) {
        if (s->group)
            host_android_multicast(0);
        close(s->fd);
        free(s);
    }
}
