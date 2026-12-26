/* udp_win32.c: a UDP socket (net_sock.h) on Windows. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdlib.h>
#include <string.h>

#include "net_sock.h"

struct rm_udp { SOCKET s; };

static int net_init(void)
{
    static int done, ok;
    if (!done) {
        WSADATA w;
        done = 1;
        ok = WSAStartup(MAKEWORD(2, 2), &w) == 0;
    }
    return ok;
}

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

/* As in udp_posix.c: on each network with neighbours, since the default one can be a VPN's or a virtual machine's.
   Joins the group there (p NULL), or sends to everybody there. -1: there is none. */
static int each_network(SOCKET s, uint32_t group, uint16_t port, const void *p, int n)
{
    INTERFACE_INFO list[32];
    DWORD got = 0;
    int done = -1;
    if (WSAIoctl(s, SIO_GET_INTERFACE_LIST, NULL, 0, list, sizeof list, &got, NULL, NULL) != 0)
        return -1;
    for (DWORD i = 0; i < got / sizeof list[0]; i++) {
        const u_long want = IFF_UP | IFF_BROADCAST;
        struct in_addr at = list[i].iiAddress.AddressIn.sin_addr;
        struct sockaddr_in a;
        if ((list[i].iiFlags & want) != want || (list[i].iiFlags & (IFF_LOOPBACK | IFF_POINTTOPOINT)))
            continue;
        if (!p) {
            struct ip_mreq m;
            m.imr_multiaddr.s_addr = htonl(group);
            m.imr_interface = at;
            if (setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char *)&m, sizeof m) == 0)
                done = 0;
            continue;
        }
        memset(&a, 0, sizeof a);
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        a.sin_addr.s_addr = htonl(group);
        if (group != 0xFFFFFFFFu)
            setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, (const char *)&at, sizeof at);
        else
            a.sin_addr.s_addr = at.s_addr | ~list[i].iiNetmask.AddressIn.sin_addr.s_addr;
        if (sendto(s, (const char *)p, n, 0, (struct sockaddr *)&a, sizeof a) == n)
            done = n;
    }
    return done;
}

rm_udp *rm_udp_open(uint16_t port, uint32_t group)
{
    struct sockaddr_in a;
    rm_udp *h;
    SOCKET s;
    BOOL one = TRUE, no = FALSE;
    u_long nb = 1;
    DWORD got, loop = 1, ttl = 1;
    if (!net_init())
        return NULL;
    s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET)
        return NULL;
    if (group)          /* several copies on one machine share the group's port */
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof one);
    else                /* and only one has this port, whoever asks */
        setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&one, sizeof one);
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&one, sizeof one);
    ioctlsocket(s, FIONBIO, &nb);
    /* a datagram to a copy that has gone must not make the next receive fail */
    WSAIoctl(s, SIO_UDP_CONNRESET, &no, sizeof no, NULL, 0, &got, NULL, NULL);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0) {
        closesocket(s);
        return NULL;
    }
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_LOOP, (const char *)&loop, sizeof loop);
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, (const char *)&ttl, sizeof ttl);
    if (group) {
        struct ip_mreq m;
        m.imr_multiaddr.s_addr = htonl(group);
        m.imr_interface.s_addr = htonl(INADDR_ANY);
        if (each_network(s, group, 0, NULL, 0) < 0)
            setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char *)&m, sizeof m);
    }
    if (!(h = calloc(1, sizeof *h))) {
        closesocket(s);
        return NULL;
    }
    h->s = s;
    return h;
}

uint16_t rm_udp_port(rm_udp *h)
{
    struct sockaddr_in a;
    int n = sizeof a;
    if (getsockname(h->s, (struct sockaddr *)&a, &n) != 0)
        return 0;
    return ntohs(a.sin_port);
}

int rm_udp_send(rm_udp *h, const RmNetAddr *to, const void *p, int n)
{
    struct sockaddr_in a;
    if (to->ip == 0xFFFFFFFFu || to->ip >> 28 == 0xE) {
        int k = each_network(h->s, to->ip, to->port, p, n);
        if (k >= 0)
            return k;
    }
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(to->port);
    a.sin_addr.s_addr = htonl(to->ip);
    return sendto(h->s, (const char *)p, n, 0, (struct sockaddr *)&a, sizeof a);
}

int rm_udp_recv(rm_udp *h, RmNetAddr *from, void *p, int cap)
{
    struct sockaddr_in a;
    int al = sizeof a, n;
    n = recvfrom(h->s, (char *)p, cap, 0, (struct sockaddr *)&a, &al);
    if (n < 0)
        return -1;
    if (from) {
        from->ip = ntohl(a.sin_addr.s_addr);
        from->port = ntohs(a.sin_port);
    }
    return n;
}

void rm_udp_close(rm_udp *h)
{
    if (h) {
        closesocket(h->s);
        free(h);
    }
}
