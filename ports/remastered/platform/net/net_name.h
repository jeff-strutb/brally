/* net_name.h: the player's name in network games (net_name.c). */
#ifndef RM_NET_NAME_H
#define RM_NET_NAME_H
#include "rm_net.h"

enum { RM_NET_NAME_MOST = 10 };         /* letters */

const char *rm_net_name(void);
void rm_net_name_set(const char *name);         /* and keeps it */
/* A name as the games' fonts can write it; out has RM_NET_NAME bytes. */
void rm_net_name_clean(char *out, const char *name);
#endif
