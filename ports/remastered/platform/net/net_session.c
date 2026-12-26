/* net_session.c: a game on the local network: finding one, joining it, the lobby, and who is still there. */
#include <stdio.h>
#include <stdlib.h>

#include "net_int.h"

/* VERSION goes up whenever a packet, the race's state or how the cars drive changes: machines that differ in one of
   them do not race each other. */
enum { MAGIC = 0x4754, VERSION = 1 };

#define SILENCE_MS      5000.0          /* after which a machine counts as gone */
#define LOAD_MS         60000.0         /* the longest a race is waited for */
#define END_MS          8000.0          /* and those who have not seen its end */
#define ANNOUNCE_MS     1000.0
#define REPEAT_MS       100.0           /* the lobby, and a guest's part of it */
#define FORGET_MS       4000.0          /* a game that is not heard of any more */
#define QUIET_MS        250.0           /* a way that is silent for so long is not relied on alone */
#define DEAF_MS         2500.0          /* so long counts what the other side says of its hearing */
#define GIVE_UP_MS      3000.0          /* in the lobby a way that is silent for so long is left */
#define SPARE_MS        10000.0         /* so long a guest that has a good way looks for a spare one */

RmNetSession g_rm_net;
Peer g_rm_peer[RM_NET_PLAYERS];

static RmNetPlayer s_own;                 /* this machine's player as the player has it */
static uint8_t s_rules;                 /* goes up when everybody has to be ready anew */
static uint32_t s_lobbyNumber;          /* the host's: of the lobby packets; a guest's: the newest it has */
static int s_changed;                   /* something is worth telling at once */
static double s_announced, s_told, s_phaseSince;
static RmNetGame s_asked;                 /* the game that is being joined */
static RmNetAddr s_better;              /* a guest's: a better way to its host, which it has asked to be used */
static uint8_t s_buffer[RM_NET_MAX_DATA];

/* ---- packets ---- */
static uint32_t now_low(void) { return (uint32_t)(uint64_t)rm_sock_ms(); }

Wire net_begin(int type, const Peer *to)
{
    Wire w = { s_buffer, s_buffer + sizeof s_buffer, 0 };
    uint32_t echo = 0;

    /* The peer's own time, moved on by how long it has lain here: what it is short of the peer's clock when it
       comes back is the way there and back. */
    if (to && to->theirTime)
        echo = to->theirTime + (uint32_t)(rm_sock_ms() - to->heard);
    wire_put(&w, MAGIC, 2);
    wire_put(&w, VERSION, 1);
    wire_put(&w, (uint32_t)type, 1);
    wire_put(&w, g_rm_net.session, 4);
    wire_put(&w, (uint32_t)g_rm_net.me, 1);
    wire_put(&w, now_low() | 1u, 4);
    wire_put(&w, echo, 4);
    return w;
}

/* Nothing comes any more by the way that is used, and there is a spare one. */
static int quiet(const Peer *p) { return p->spare.ip && p->spareCame > 0.0 && rm_sock_ms() - p->came > QUIET_MS; }

int net_end(Wire *w, const Peer *to)
{
    int n = (int)(w->p - s_buffer);

    if (w->bad)
        return -1;
    if (to && (quiet(to) || (to->spare.ip && rm_sock_ms() < to->deaf))) {
        /* By both, until it is known that the better one works again. Whether it went out is then the spare one's to
           say: the other takes everything and may lose it. */
        rm_sock_send(&to->at, s_buffer, n);
        return rm_sock_send(&to->spare, s_buffer, n);
    }
    if (to)
        return rm_sock_send(&to->at, s_buffer, n);
    rm_sock_send_all(s_buffer, n);
    return 0;
}

float net_rtt_least(const Peer *p)
{
    int n = p->rtts < RM_NET_SAMPLES ? p->rtts : RM_NET_SAMPLES;
    float least = -1.0f;

    for (int i = 0; i < n; i++)
        if (least < 0.0f || p->rtt[i] < least)
            least = p->rtt[i];
    return least;
}

float net_rtt_jitter(const Peer *p)
{
    int n = p->rtts < RM_NET_SAMPLES ? p->rtts : RM_NET_SAMPLES;
    float least = net_rtt_least(p), sum = 0.0f;

    for (int i = 0; i < n; i++)
        sum += p->rtt[i] - least;
    return n ? sum / (float)n : 0.0f;
}

/* Something came from a peer. */
static void heard(Peer *p, uint32_t time, uint32_t echo)
{
    p->heard = rm_sock_ms();
    p->theirTime = time;
    if (echo) {
        int32_t rtt = (int32_t)(now_low() - echo);

        if (rtt >= 0 && rtt < 10000)
            p->rtt[p->rtts++ % RM_NET_SAMPLES] = (float)rtt;
    }
}

static void put_name(Wire *w, const char *name) { wire_bytes(w, name, RM_NET_NAME); }

static void get_name(Wire *w, char *name)
{
    const uint8_t *p = wire_take(w, RM_NET_NAME);

    memset(name, 0, RM_NET_NAME);
    if (p)
        memcpy(name, p, RM_NET_NAME - 1);
}

static void refuse(const RmNetAddr *to, int why)
{
    Peer p = { .at = *to };
    Wire w = net_begin(PK_REFUSE, &p);

    wire_put(&w, (uint32_t)why, 1);
    net_end(&w, &p);
}

/* ---- the state of things ---- */
static void forget_everything(void)
{
    memset(&g_rm_net.lobby, 0, sizeof g_rm_net.lobby);
    memset(g_rm_peer, 0, sizeof g_rm_peer);
    g_rm_net.host = 0;
    g_rm_net.me = 0;
    g_rm_net.session = 0;
    s_rules = 0;
    s_lobbyNumber = 0;
    s_better = (RmNetAddr){ 0 };
    s_announced = s_told = -1e9;
    s_own.ready = s_own.loaded = s_own.done = 0;
    net_race_reset();
}

/* The game is over for this machine. */
static void end_with(int why)
{
    forget_everything();
    rm_sock_close();
    net_race_free();
    g_rm_net.state = RM_NET_OFF;
    g_rm_net.ended = why;
}

static int open_network(const RmNetPlayer *own, int host)
{
    if (g_rm_net.state != RM_NET_OFF)
        rm_net_leave();
    forget_everything();
    s_own = *own;
    s_own.present = 1;
    s_own.ready = s_own.loaded = s_own.done = 0;
    s_own.name[RM_NET_NAME - 1] = 0;
    g_rm_net.games = 0;
    g_rm_net.ended = RM_NET_END_NONE;
    if (rm_sock_open(host) != 0) {
        g_rm_net.ended = RM_NET_END_NO_NETWORK;
        return -1;
    }
    return 0;
}

int rm_net_host(const RmNetPlayer *own, const RmNetRules *rules)
{
    if (open_network(own, 1) != 0)
        return -1;
    g_rm_net.state = RM_NET_IN_GAME;
    g_rm_net.host = 1;
    g_rm_net.session = (uint32_t)(rm_sock_id() ^ rm_sock_id() >> 32) + now_low();
    g_rm_net.lobby.rules = *rules;
    g_rm_net.lobby.player[0] = s_own;
    return 0;
}

int rm_net_search(const RmNetPlayer *own)
{
    if (open_network(own, 0) != 0)
        return -1;
    g_rm_net.state = RM_NET_SEARCHING;
    return 0;
}

void rm_net_join(const RmNetGame *game)
{
    if (g_rm_net.state != RM_NET_SEARCHING)
        return;
    if (!game->same) {
        g_rm_net.ended = RM_NET_END_VERSION;
        return;
    }
    s_asked = *game;
    forget_everything();
    g_rm_net.ended = RM_NET_END_NONE;
    g_rm_net.session = s_asked.session;
    g_rm_peer[0].at = s_asked.at;
    g_rm_peer[0].heard = g_rm_peer[0].came = g_rm_peer[0].since = rm_sock_ms();
    g_rm_net.state = RM_NET_JOINING;
}

/* The search goes on after a game could not be joined, or was left by its host. */
static void search_again(int why)
{
    forget_everything();
    g_rm_net.games = 0;
    g_rm_net.state = RM_NET_SEARCHING;
    g_rm_net.ended = why;
}

static void say_leaving(const Peer *to)
{
    for (int i = 0; i < 3; i++) {       /* nobody will say it again */
        Wire w = net_begin(PK_LEAVE, to);
        net_end(&w, to);
    }
}

void rm_net_leave(void)
{
    if (g_rm_net.state == RM_NET_OFF)
        return;
    if (g_rm_net.state != RM_NET_SEARCHING) {
        if (!g_rm_net.host)
            say_leaving(&g_rm_peer[0]);
        for (int i = 1; g_rm_net.host && i < RM_NET_PLAYERS; i++)
            if (g_rm_net.lobby.player[i].present)
                say_leaving(&g_rm_peer[i]);
    }
    end_with(RM_NET_END_NONE);
}

static RmNetPlayer *me(void) { return &g_rm_net.lobby.player[g_rm_net.me]; }

int rm_net_players(void)
{
    int n = 0;

    for (int i = 0; i < RM_NET_PLAYERS; i++)
        n += g_rm_net.lobby.player[i].present;
    return n;
}

int rm_net_is_racer(int player) { return g_rm_net.lobby.racers >> player & 1; }

/* ---- the lobby ---- */
/* A player's own choice: the car, its paint and its set-up. */
static void take_setup(RmNetPlayer *p, const RmNetPlayer *from)
{
    p->car = from->car;
    p->coloured = from->coloured;
    memcpy(p->rgb, from->rgb, sizeof p->rgb);
    p->automatic = from->automatic;
    p->tires = from->tires;
    p->suspension = from->suspension;
}

static int same_setup(const RmNetPlayer *a, const RmNetPlayer *b)
{
    return a->car == b->car && a->coloured == b->coloured && !memcmp(a->rgb, b->rgb, sizeof a->rgb) &&
           a->automatic == b->automatic && a->tires == b->tires && a->suspension == b->suspension;
}

void rm_net_set_own(const RmNetPlayer *own)
{
    if (g_rm_net.lobby.phase != RM_NET_PHASE_LOBBY || same_setup(&s_own, own))
        return;
    take_setup(&s_own, own);
    s_own.ready = 0;
    if (g_rm_net.state == RM_NET_IN_GAME)
        *me() = s_own;
    s_changed = 1;
}

void rm_net_set_ready(int ready)
{
    if (g_rm_net.state != RM_NET_IN_GAME || g_rm_net.lobby.phase != RM_NET_PHASE_LOBBY)
        return;
    s_own.ready = ready != 0 && s_own.car != RM_NET_NO_CAR;
    *me() = s_own;
    s_changed = 1;
}

void rm_net_set_rules(const RmNetRules *rules)
{
    RmNetLobby *l = &g_rm_net.lobby;

    if (!g_rm_net.host || l->phase != RM_NET_PHASE_LOBBY || !memcmp(&l->rules, rules, sizeof *rules))
        return;
    l->rules = *rules;
    s_rules++;
    for (int i = 0; i < RM_NET_PLAYERS; i++)
        l->player[i].ready = 0;
    s_own.ready = 0;
    s_changed = 1;
}

int rm_net_can_start(void)
{
    const RmNetLobby *l = &g_rm_net.lobby;

    if (g_rm_net.state != RM_NET_IN_GAME || !g_rm_net.host || l->phase != RM_NET_PHASE_LOBBY || rm_net_players() < 2)
        return 0;
    for (int i = 0; i < RM_NET_PLAYERS; i++)
        if (l->player[i].present && (!l->player[i].ready || l->player[i].car == RM_NET_NO_CAR))
            return 0;
    return 1;
}

/* The ticks that a player's controls wait, so that on most of them they are there in time and nobody has to guess:
   the way to the host. One that waits longer than three is felt, and guessing is better. */
static int delay_for(const Peer *p)
{
    float ticks = (net_rtt_least(p) * 0.5f + net_rtt_jitter(p)) / (float)RM_NET_TICK_MS;

    return ticks > 2.0f ? 3 : ticks > 1.0f ? 2 : 1;
}

void rm_net_start(uint32_t seed)
{
    RmNetLobby *l = &g_rm_net.lobby;

    if (!rm_net_can_start())
        return;
    l->player[0].delay = 1;
    l->racers = 0;
    for (int i = 0; i < RM_NET_PLAYERS; i++) {
        RmNetPlayer *p = &l->player[i];
        p->ready = p->loaded = p->done = 0;
        l->racers |= (uint8_t)(p->present << i);
        if (i && p->present) {
            p->delay = (uint8_t)delay_for(&g_rm_peer[i]);
            if (p->delay > l->player[0].delay)
                l->player[0].delay = p->delay;
        }
    }
    s_own.ready = s_own.loaded = s_own.done = 0;
    s_own.delay = l->player[0].delay;
    if (++l->race == 0)
        l->race = 1;
    l->seed = seed;
    l->phase = RM_NET_PHASE_LOADING;
    s_rules++;
    s_phaseSince = rm_sock_ms();
    net_race_reset();
    s_changed = 1;
}

void rm_net_set_loaded(void)
{
    s_own.loaded = me()->loaded = g_rm_net.lobby.race;
    s_changed = 1;
}

void rm_net_set_done(void)
{
    if (s_own.done == g_rm_net.lobby.race)
        return;
    s_own.done = me()->done = g_rm_net.lobby.race;
    s_changed = 1;
}

/* The host's, after a race. Who has left it is forgotten now, and everybody has to be ready anew. */
static void open_lobby(void)
{
    RmNetLobby *l = &g_rm_net.lobby;

    l->phase = RM_NET_PHASE_LOBBY;
    s_rules++;
    s_own.ready = 0;
    for (int i = 0; i < RM_NET_PLAYERS; i++)
        if (l->player[i].present)
            l->player[i].ready = 0;
        else
            memset(&l->player[i], 0, sizeof l->player[i]);
    s_changed = 1;
}

void rm_net_call_off(void)
{
    if (g_rm_net.state == RM_NET_IN_GAME && g_rm_net.host && g_rm_net.lobby.phase != RM_NET_PHASE_LOBBY && s_own.done != g_rm_net.lobby.race)
        open_lobby();
}

/* The lobby is open, and the host has not seen the race's end. */
int rm_net_called_off(void)
{
    return g_rm_net.state == RM_NET_IN_GAME && g_rm_net.lobby.phase == RM_NET_PHASE_LOBBY && g_rm_net.lobby.player[0].done != g_rm_net.lobby.race;
}

/* ---- telling the others ---- */
static void send_here(const Peer *to)
{
    const RmNetLobby *l = &g_rm_net.lobby;
    Wire w = net_begin(PK_HERE, to);

    wire_put(&w, (uint32_t)rm_net_players(), 1);
    wire_put(&w, l->rules.track, 1);
    wire_put(&w, l->rules.mirrored, 1);
    wire_put(&w, l->phase != RM_NET_PHASE_LOBBY, 1);
    put_name(&w, l->player[0].name);
    net_end(&w, to);
}

static void put_player(Wire *w, const RmNetPlayer *p)
{
    wire_put(w, p->present, 1);
    wire_put(w, p->car, 1);
    wire_put(w, p->coloured, 1);
    wire_bytes(w, p->rgb, 3);
    wire_put(w, p->automatic, 1);
    wire_put(w, p->tires, 1);
    wire_put(w, p->suspension, 1);
    wire_put(w, p->ready, 1);
    wire_put(w, p->loaded, 1);
    wire_put(w, p->done, 1);
    wire_put(w, p->delay, 1);
    wire_put(w, p->ping, 2);
    put_name(w, p->name);
}

static RmNetPlayer get_player(Wire *w)
{
    RmNetPlayer p = { 0 };

    p.present = wire_get(w, 1) != 0;
    p.car = (uint8_t)wire_get(w, 1);
    if (p.car != RM_NET_NO_CAR)
        p.car &= 15;
    p.coloured = wire_get(w, 1) != 0;
    for (int i = 0; i < 3; i++)
        p.rgb[i] = (uint8_t)wire_get(w, 1);
    p.automatic = wire_get(w, 1) != 0;
    p.tires = (uint8_t)clampi((int)wire_get(w, 1), 0, 2);
    p.suspension = (uint8_t)clampi((int)wire_get(w, 1), 0, 2);
    p.ready = wire_get(w, 1) != 0;
    p.loaded = (uint8_t)wire_get(w, 1);
    p.done = (uint8_t)wire_get(w, 1);
    p.delay = (uint8_t)wire_get(w, 1);
    p.ping = (uint16_t)wire_get(w, 2);
    get_name(w, p.name);
    if (p.delay > 8)
        p.delay = 8;
    return p;
}

static void send_lobby(int player)
{
    const RmNetLobby *l = &g_rm_net.lobby;
    Wire w = net_begin(PK_LOBBY, &g_rm_peer[player]);

    wire_put(&w, ++s_lobbyNumber, 4);
    wire_put(&w, (uint32_t)player, 1);
    wire_put(&w, s_rules, 1);
    wire_put(&w, l->phase, 1);
    wire_put(&w, l->race, 1);
    wire_put(&w, l->rules.track, 1);
    wire_put(&w, l->rules.mirrored, 1);
    wire_put(&w, l->rules.weather, 1);
    wire_put(&w, l->rules.laps, 1);
    wire_put(&w, l->rules.catch_up, 1);
    wire_put(&w, l->racers, 1);
    wire_put(&w, l->seed, 4);
    for (int i = 0; i < RM_NET_PLAYERS; i++)
        put_player(&w, &l->player[i]);
    net_end(&w, &g_rm_peer[player]);
}

static void send_player(void)
{
    Wire w = net_begin(PK_PLAYER, &g_rm_peer[0]);

    wire_put(&w, s_rules, 1);
    put_player(&w, &s_own);
    net_end(&w, &g_rm_peer[0]);
}

static void send_join(const Peer *to)
{
    uint64_t id = rm_sock_id();
    Wire w = net_begin(PK_JOIN, to);

    wire_put(&w, (uint32_t)id, 4);
    wire_put(&w, (uint32_t)(id >> 32), 4);
    put_player(&w, &s_own);
    net_end(&w, to);
}

/* ---- hearing from them ---- */
static int same_address(const RmNetAddr *a, const RmNetAddr *b) { return a->ip == b->ip && a->port == b->port; }

/* Another way to the same machine from now on. Bluetooth, if it was that, stays as the spare one. */
static void go_by(Peer *p, RmNetAddr at)
{
    RmNetAddr was = p->at;

    p->at = at;
    p->rtts = 0;                        /* measured anew */
    p->theirTime = 0;
    p->heard = p->came = p->since = rm_sock_ms();
    p->deaf = 0.0;
    if (rm_sock_rank(&at) == 0) {
        p->spare = (RmNetAddr){ 0 };
    } else if (rm_sock_rank(&was) == 0) {
        p->spare = was;
        p->spareCame = p->spareSince = p->heard;
        p->spareTold = -1e9;
    }
}

/* Something came from a peer by one of its two ways. The spare one's time is not the way's that is used. */
static void heard_by(Peer *p, const RmNetAddr *from, uint32_t time, uint32_t echo)
{
    int by_spare = !same_address(from, &p->at);

    heard(p, time, by_spare && !quiet(p) ? 0 : echo);
    if (by_spare)
        p->spareCame = p->heard;
    else
        p->came = p->heard;
}

static int is_spare(const Peer *p, const RmNetAddr *from) { return p->spare.ip && same_address(&p->spare, from); }

/* The host's: which guest a packet is from. A machine that comes with another address, having changed its network,
   is a stranger, and joins anew. */
static int guest_at(const RmNetAddr *from)
{
    for (int i = 1; i < RM_NET_PLAYERS; i++)
        if (g_rm_net.lobby.player[i].present && (same_address(&g_rm_peer[i].at, from) || is_spare(&g_rm_peer[i], from)))
            return i;
    return -1;
}

static void drop_guest(int i)
{
    if (g_rm_net.lobby.phase == RM_NET_PHASE_LOBBY)
        memset(&g_rm_net.lobby.player[i], 0, sizeof g_rm_net.lobby.player[i]);
    else
        g_rm_net.lobby.player[i].present = 0;
    memset(&g_rm_peer[i], 0, sizeof g_rm_peer[i]);
    s_changed = 1;
}

/* What a guest says of itself, as far as the host takes it. */
static void take_own_part(int i, const RmNetPlayer *said, int rules)
{
    RmNetPlayer *p = &g_rm_net.lobby.player[i];

    if (g_rm_net.lobby.phase == RM_NET_PHASE_LOBBY) {
        int ready = said->ready && rules == s_rules;

        if (!same_setup(p, said) || p->ready != ready)
            s_changed = 1;
        take_setup(p, said);
        p->ready = (uint8_t)ready;
    }
    p->loaded = said->loaded;
    p->done = said->done;
}

static void take_join(Wire *w, const RmNetAddr *from, uint32_t time)
{
    uint64_t id = wire_get(w, 4);
    RmNetPlayer said;
    int free = -1;

    id |= (uint64_t)wire_get(w, 4) << 32;
    said = get_player(w);
    if (w->bad)
        return;
    for (int i = RM_NET_PLAYERS - 1; i > 0; i--) {
        if (g_rm_net.lobby.player[i].present && g_rm_peer[i].id == id) {
            if (rm_sock_rank(from) > rm_sock_rank(&g_rm_peer[i].at) || (rm_sock_rank(from) > 0 && quiet(&g_rm_peer[i])))
                go_by(&g_rm_peer[i], *from);    /* it has found a better way here, and keeps its place */
            if (same_address(&g_rm_peer[i].at, from)) {
                send_lobby(i);          /* it has not heard yet */
                return;
            }
            drop_guest(i);              /* the same machine from another address */
        }
        if (!g_rm_net.lobby.player[i].present)
            free = i;
    }
    if (g_rm_net.lobby.phase != RM_NET_PHASE_LOBBY) {
        refuse(from, RM_NET_END_RACING);
        return;
    }
    if (free < 0) {
        refuse(from, RM_NET_END_FULL);
        return;
    }
    memset(&g_rm_peer[free], 0, sizeof g_rm_peer[free]);
    g_rm_peer[free].at = *from;
    g_rm_peer[free].id = id;
    heard_by(&g_rm_peer[free], from, time, 0);
    said.present = 1;
    said.ready = said.loaded = said.done = 0;
    g_rm_net.lobby.player[free] = said;
    send_lobby(free);
    s_changed = 1;
}

static void take_here(Wire *w, const RmNetAddr *from, uint32_t session, int same)
{
    RmNetGame g = { .session = session, .at = *from, .heard = rm_sock_ms() };
    int i;

    g.same = (uint8_t)same;
    g.players = (uint8_t)wire_get(w, 1);
    g.track = (uint8_t)clampi((int)wire_get(w, 1), 0, 4);
    g.mirrored = wire_get(w, 1) != 0;
    g.racing = wire_get(w, 1) != 0;
    get_name(w, g.host);
    if (w->bad)
        return;
    for (i = 0; i < g_rm_net.games; i++)
        if (g_rm_net.found[i].session == session)
            break;
    if (i == RM_NET_GAMES)
        return;
    g.heardThere = g.heard;
    /* A host is heard by every way there is to it: the one that was first stays, unless it is silent now or the other is
       better. */
    if (i < g_rm_net.games) {
        const RmNetGame *had = &g_rm_net.found[i];

        if (g.heard - had->heardThere < FORGET_MS && rm_sock_rank(from) <= rm_sock_rank(&had->at)) {
            g.at = had->at;
            if (!same_address(&had->at, from))
                g.heardThere = had->heardThere;
        }
    } else {
        g_rm_net.games++;
    }
    g_rm_net.found[i] = g;
}

static void take_lobby(Wire *w)
{
    RmNetLobby l = { 0 };
    uint32_t number = wire_get(w, 4);
    int mine = (int)wire_get(w, 1);
    int rules = (int)wire_get(w, 1);

    l.phase = (uint8_t)wire_get(w, 1);
    l.race = (uint8_t)wire_get(w, 1);
    l.rules.track = (uint8_t)clampi((int)wire_get(w, 1), 0, 4);
    l.rules.mirrored = wire_get(w, 1) != 0;
    l.rules.weather = (uint8_t)clampi((int)wire_get(w, 1), 0, 4);
    l.rules.laps = (uint8_t)clampi((int)wire_get(w, 1), 1, 12);
    l.rules.catch_up = wire_get(w, 1) != 0;
    l.racers = (uint8_t)wire_get(w, 1);
    l.seed = wire_get(w, 4);
    for (int i = 0; i < RM_NET_PLAYERS; i++)
        l.player[i] = get_player(w);
    if (w->bad || mine < 1 || mine >= RM_NET_PLAYERS || !l.player[mine].present || l.phase > RM_NET_PHASE_RACE)
        return;
    if (g_rm_net.state == RM_NET_IN_GAME && (int32_t)(number - s_lobbyNumber) <= 0)
        return;                         /* overtaken by a newer one */
    if (g_rm_net.state == RM_NET_JOINING) {
        g_rm_net.state = RM_NET_IN_GAME;
            s_rules = (uint8_t)(rules - 1);
    }
    s_lobbyNumber = number;
    if (l.race != g_rm_net.lobby.race)
        net_race_reset();
    if (rules != s_rules) {
        s_rules = (uint8_t)rules;
        s_own.ready = 0;
        s_changed = 1;
    }
    s_own.delay = l.player[mine].delay;
    s_own.ping = l.player[mine].ping;
    if (l.phase != RM_NET_PHASE_LOBBY) {
        /* What is raced with is what the host had when it started the race: a change that crossed that on its way
           comes too late. */
        take_setup(&s_own, &l.player[mine]);
        s_own.ready = 0;
    }
    /* Otherwise the player's own part is the player's: the host's copy of it is older. */
    l.player[mine] = s_own;
    g_rm_net.lobby = l;
    g_rm_net.me = mine;
}

/* A guest that came by a slow way, because it was there first, goes over to a better one while everybody is in the
   lobby. */
static int may_change_way(void)
{
    return g_rm_net.state == RM_NET_IN_GAME && !g_rm_net.host && g_rm_net.lobby.phase == RM_NET_PHASE_LOBBY &&
           rm_sock_rank(&g_rm_peer[0].at) < 2;
}

/* ---- the spare way ---- */
/* A guest that plays by Wi-Fi keeps its link by Bluetooth, and says so by it once a second, as the host does in answer.
   When the Wi-Fi falls silent in the middle of a race, both send by both ways until it is back. */
static void send_spare(Peer *p)
{
    uint64_t id = rm_sock_id();
    Peer by = *p;
    Wire w;

    by.at = p->spare;
    by.spare = (RmNetAddr){ 0 };
    w = net_begin(PK_SPARE, &by);
    wire_put(&w, (uint32_t)id, 4);
    wire_put(&w, (uint32_t)(id >> 32), 4);
    wire_put(&w, (uint32_t)p->wasQuiet, 1);
    net_end(&w, &by);
}

static void take_spare(Wire *w, const RmNetAddr *from)
{
    uint64_t id = wire_get(w, 4);
    Peer *p = NULL;
    int not_heard;

    id |= (uint64_t)wire_get(w, 4) << 32;
    not_heard = (int)wire_get(w, 1);
    if (w->bad || rm_sock_rank(from) != 0)
        return;
    if (!g_rm_net.host && is_spare(&g_rm_peer[0], from))
        p = &g_rm_peer[0];
    for (int i = 1; g_rm_net.host && i < RM_NET_PLAYERS; i++)
        if (g_rm_net.lobby.player[i].present && g_rm_peer[i].id == id)
            p = &g_rm_peer[i];
    if (!p || same_address(&p->at, from))
        return;
    if (!is_spare(p, from)) {
        p->spare = *from;
        p->spareSince = rm_sock_ms();
        p->spareTold = -1e9;
    }
    p->heard = p->spareCame = rm_sock_ms();
    p->deaf = not_heard ? p->heard + DEAF_MS : 0.0;
}

static void step_spare(Peer *p, double now)
{
    int is_quiet = quiet(p), lobby = g_rm_net.lobby.phase == RM_NET_PHASE_LOBBY;

    if (!p->spare.ip)
        return;
    if (lobby && now - (p->spareCame > p->spareSince ? p->spareCame : p->spareSince) > FORGET_MS) {
        if (p->spareCame > 0.0)
            p->since = now;             /* it was there: another is looked for */
        p->spare = (RmNetAddr){ 0 };
        return;
    }
    if (lobby && is_quiet && now - p->came > GIVE_UP_MS) {
        go_by(p, p->spare);
        return;
    }
    if (is_quiet != p->wasQuiet || now - p->spareTold >= ANNOUNCE_MS) {
        p->wasQuiet = is_quiet;
        p->spareTold = now;
        send_spare(p);
    }
}

static void take_packet(uint8_t *data, int size, const RmNetAddr *from)
{
    Wire w = { data, data + size, 0 };
    uint32_t magic = wire_get(&w, 2), version = wire_get(&w, 1), type = wire_get(&w, 1), session = wire_get(&w, 4);
    uint32_t time, echo;
    int player;

    wire_get(&w, 1);
    time = wire_get(&w, 4);
    echo = wire_get(&w, 4);
    if (w.bad || magic != MAGIC)
        return;
    if (type == PK_QUERY) {
        if (g_rm_net.state == RM_NET_IN_GAME && g_rm_net.host) {
            Peer asker = { .at = *from };
            send_here(&asker);
        }
        return;
    }
    if (version != VERSION) {
        if (type == PK_HERE && g_rm_net.state == RM_NET_SEARCHING)
            take_here(&w, from, session, 0);    /* listed, but not to be joined */
        if (type == PK_JOIN && g_rm_net.host && session == g_rm_net.session)
            refuse(from, RM_NET_END_VERSION);
        return;
    }
    if (type == PK_HERE) {
        if (g_rm_net.state == RM_NET_SEARCHING) {
            take_here(&w, from, session, 1);
        } else if (may_change_way() && session == g_rm_net.session && rm_sock_rank(from) > rm_sock_rank(&g_rm_peer[0].at)) {
            Peer host = { .at = *from };
            s_better = *from;
            send_join(&host);           /* the host's answer, a lobby, comes by it: see below */
        } else if (g_rm_net.state == RM_NET_IN_GAME && !g_rm_net.host && session == g_rm_net.session && rm_sock_rank(from) == 0 &&
                   rm_sock_rank(&g_rm_peer[0].at) > 0 && !is_spare(&g_rm_peer[0], from)) {
            g_rm_peer[0].spare = *from;
            g_rm_peer[0].spareCame = 0.0;       /* (until it answers) */
            g_rm_peer[0].spareSince = rm_sock_ms();
            g_rm_peer[0].spareTold = -1e9;
        }
        return;
    }
    if (session != g_rm_net.session || (g_rm_net.state != RM_NET_JOINING && g_rm_net.state != RM_NET_IN_GAME))
        return;
    if (type == PK_SPARE) {
        if (g_rm_net.state == RM_NET_IN_GAME)
            take_spare(&w, from);
        return;
    }
    if (g_rm_net.host) {
        if (type == PK_JOIN) {
            take_join(&w, from, time);
            return;
        }
        player = guest_at(from);
        if (player < 0)
            return;
        heard_by(&g_rm_peer[player], from, time, echo);
        if (type == PK_PLAYER) {
            int rules = (int)wire_get(&w, 1);
            RmNetPlayer said = get_player(&w);
            if (!w.bad)
                take_own_part(player, &said, rules);
        } else if (type == PK_LEAVE) {
            drop_guest(player);
        } else {
            net_race_packet((int)type, &w, player);
        }
        return;
    }
    if (type == PK_LOBBY && may_change_way() && s_better.ip && same_address(from, &s_better)) {
        go_by(&g_rm_peer[0], *from);
        s_better = (RmNetAddr){ 0 };
    }
    if (!same_address(from, &g_rm_peer[0].at) && !is_spare(&g_rm_peer[0], from))
        return;
    heard_by(&g_rm_peer[0], from, time, echo);
    switch (type) {
    case PK_REFUSE: {
        int why = (int)wire_get(&w, 1);
        search_again(why > RM_NET_END_NONE && why <= RM_NET_END_VERSION ? why : RM_NET_END_LOST);
        break;
    }
    case PK_LEAVE:
        search_again(RM_NET_END_HOST_LEFT);
        break;
    case PK_LOBBY:
        take_lobby(&w);
        break;
    default:
        if (g_rm_net.state == RM_NET_IN_GAME)
            net_race_packet((int)type, &w, 0);
        break;
    }
}

/* ---- the step ---- */
static void send_query(double now)
{
    if (now - s_announced >= ANNOUNCE_MS) {
        Wire w = net_begin(PK_QUERY, NULL);
        net_end(&w, NULL);
        s_announced = now;
    }
}

static void step_search(double now)
{
    int n = 0;

    for (int i = 0; i < g_rm_net.games; i++)
        if (now - g_rm_net.found[i].heard < FORGET_MS)
            g_rm_net.found[n++] = g_rm_net.found[i];
    g_rm_net.games = n;
    send_query(now);
}

static void step_host(double now)
{
    RmNetLobby *l = &g_rm_net.lobby;
    int all_loaded = 1, all_done = 1;

    for (int i = 1; i < RM_NET_PLAYERS; i++) {
        if (!l->player[i].present)
            continue;
        if (now - g_rm_peer[i].heard > SILENCE_MS) {
            drop_guest(i);
            continue;
        }
        step_spare(&g_rm_peer[i], now);
        l->player[i].ping = (uint16_t)clampi((int)net_rtt_least(&g_rm_peer[i]), 0, 9999);
    }
    if (l->phase == RM_NET_PHASE_LOADING && now - s_phaseSince > LOAD_MS)
        for (int i = 1; i < RM_NET_PLAYERS; i++)
            if (l->player[i].present && l->player[i].loaded != l->race) {
                refuse(&g_rm_peer[i].at, RM_NET_END_LOST);
                drop_guest(i);
            }
    for (int i = 0; i < RM_NET_PLAYERS; i++)
        if (l->player[i].present) {
            all_loaded &= l->player[i].loaded == l->race;
            all_done &= l->player[i].done == l->race;
        }
    if (l->phase == RM_NET_PHASE_LOADING && all_loaded) {
        l->phase = RM_NET_PHASE_RACE;
        s_changed = 1;
    } else if (l->phase == RM_NET_PHASE_RACE) {
        if (l->player[0].done != l->race)
            s_phaseSince = now;         /* counts from the host's own end */
        if (all_done || now - s_phaseSince > END_MS)
            open_lobby();
    }

    if (l->phase == RM_NET_PHASE_LOBBY && now - s_announced >= ANNOUNCE_MS) {
        send_here(NULL);
        s_announced = now;
    }
    if (s_changed || now - s_told >= REPEAT_MS) {
        for (int i = 1; i < RM_NET_PLAYERS; i++)
            if (l->player[i].present)
                send_lobby(i);
        s_told = now;
        s_changed = 0;
    }
}

static void step_guest(double now)
{
    if (now - g_rm_peer[0].heard > SILENCE_MS) {
        search_again(RM_NET_END_LOST);
        return;
    }
    if (may_change_way() && rm_sock_rank(&g_rm_peer[0].at) == 0)
        send_query(now);                /* by Bluetooth: is there no other way? */
    if (g_rm_net.state == RM_NET_IN_GAME)
        step_spare(&g_rm_peer[0], now);
    if (!s_changed && now - s_told < REPEAT_MS)
        return;
    if (g_rm_net.state == RM_NET_JOINING)
        send_join(&g_rm_peer[0]);
    else
        send_player();
    s_told = now;
    s_changed = 0;
}

/* A guest's: it needs nothing more than it has, or it is no time to look for it. */
static int settled(double now)
{
    const Peer *host = &g_rm_peer[0];

    if (g_rm_net.state != RM_NET_IN_GAME)
        return 0;
    return g_rm_net.lobby.phase != RM_NET_PHASE_LOBBY ||
           (rm_sock_rank(&host->at) > 0 && ((host->spare.ip && host->spareCame > 0.0) || now - host->since > SPARE_MS));
}

void rm_net_step(void)
{
    static uint8_t data[RM_NET_MAX_DATA];
    RmNetAddr from;
    double now;
    int n;

    if (g_rm_net.state == RM_NET_OFF)
        return;
    while (g_rm_net.state != RM_NET_OFF && (n = rm_sock_recv(&from, data, sizeof data)) >= 0)
        take_packet(data, n, &from);
    now = rm_sock_ms();
    if (g_rm_net.state == RM_NET_SEARCHING)
        step_search(now);
    else if (g_rm_net.host)
        step_host(now);
    else if (g_rm_net.state != RM_NET_OFF)
        step_guest(now);
    if (!g_rm_net.host)
        rm_sock_settled(settled(now));
    if (g_rm_net.state == RM_NET_IN_GAME && g_rm_net.lobby.phase == RM_NET_PHASE_RACE)
        net_race_step();            /* unless the race has done it already */
    rm_sock_poll();
}
