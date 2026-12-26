/* rm_net.h: a game with other machines on the local network or nearby: finding one, the lobby, and the race's
 * controls.  It knows nothing of cars or of drawing.  Both games' code uses it (the menus' screen, tgrally's
 * rmnetwork.c; the race, brally's race_net.c), so it needs no header of either and uses plain C types.
 *
 * One machine is the host.  It announces its game, says who is in it and what is raced, and has the last word on
 * every player's controls.  The others talk to the host only.  Nothing is ever sent as "this has happened", which
 * could be lost: each side repeats what is so now, the host the whole lobby and a guest its own part of it, until
 * the other side is seen to know it.
 *
 * In a race only the controls travel.  Every machine drives all the cars itself, by the same steps (race_net.c),
 * and guesses the controls that have not arrived yet: a wrong guess is taken back and driven again.  The controls
 * count by the race's ticks from 0 on.  A packet has all that the other side does not have yet, so a lost one costs
 * nothing but its time.
 *
 * The menus' thread and the race's never run at once (race_handoff.c), and one of the two calls everything here. */
#ifndef RM_NET_H
#define RM_NET_H
#ifdef __cplusplus
extern "C" {
#endif

enum { RM_NET_PLAYERS = 4, RM_NET_NAME = 16, RM_NET_GAMES = 8, RM_NET_NO_CAR = 0xFF };

typedef struct RmNetAddr {
    unsigned ip;                /* 192.168.0.1 is 0xC0A80001; below 1 << 24 a phone's that is linked to directly */
    unsigned short port;
} RmNetAddr;

/* RmNetSession.state */
enum {
    RM_NET_OFF,
    RM_NET_SEARCHING,           /* looks for games: found[] */
    RM_NET_JOINING,             /* has asked for a place */
    RM_NET_IN_GAME              /* host or guest, in the lobby or the race */
};

/* RmNetSession.ended: why it is back at RM_NET_OFF or RM_NET_SEARCHING without having asked */
enum {
    RM_NET_END_NONE,
    RM_NET_END_NO_NETWORK,
    RM_NET_END_HOST_LEFT,
    RM_NET_END_LOST,            /* nothing was heard of the host for five seconds */
    RM_NET_END_FULL,
    RM_NET_END_RACING,          /* the game that was asked has a race on */
    RM_NET_END_VERSION          /* the other machine has another version of the game or of its data */
};

/* RmNetLobby.phase */
enum { RM_NET_PHASE_LOBBY, RM_NET_PHASE_LOADING, RM_NET_PHASE_RACE };

typedef struct RmNetPlayer {
    unsigned char present;
    unsigned char car;          /* Boss Rally's number (host_race.h), or RM_NET_NO_CAR: none is chosen yet, and it can not be ready */
    unsigned char coloured;     /* painted: rgb is its colour, else the car's own */
    unsigned char rgb[3];
    unsigned char automatic;
    unsigned char tires;        /* 0..2 (host_race.h) */
    unsigned char suspension;   /* 0..2 */
    unsigned char ready;
    unsigned char loaded;       /* the number of the race it has loaded */
    unsigned char done;         /* and of the race it has seen the end of */
    unsigned char delay;        /* ticks between its controls and what they do, from the way they have to go */
    unsigned short ping;        /* there and back, in milliseconds */
    char name[RM_NET_NAME];
} RmNetPlayer;

/* what is raced: the host's choice */
typedef struct RmNetRules {
    unsigned char track;        /* 0..4 (host_race.h) */
    unsigned char mirrored;
    unsigned char weather;      /* 0..4 */
    unsigned char laps;
    unsigned char catch_up;     /* the cars behind get more power, as in the game's own two player races */
} RmNetRules;

typedef struct RmNetLobby {
    unsigned char phase;
    unsigned char race;         /* a number for each race, never 0 */
    unsigned char racers;       /* a bit for each player the race began with.  One who leaves is not present any more,
                                   but the name and the car stay until the lobby */
    RmNetRules rules;
    unsigned seed;
    RmNetPlayer player[RM_NET_PLAYERS];     /* 0 is the host */
} RmNetLobby;

/* A game that was found. */
typedef struct RmNetGame {
    unsigned session;
    RmNetAddr at;
    double heard;               /* the clock's milliseconds */
    double heardThere;          /* the same, from the address in at */
    unsigned char players, track, mirrored, racing;
    unsigned char same;         /* its version is this one's */
    char host[RM_NET_NAME];
} RmNetGame;

typedef struct RmNetSession {
    int state;
    int ended;
    int host;                   /* 1: this machine is */
    int me;                     /* this machine's player */
    unsigned session;
    RmNetLobby lobby;
    RmNetGame found[RM_NET_GAMES];
    int games;
} RmNetSession;
extern RmNetSession g_rm_net;

/* ---- finding a game ---- */
/* own: the name, the car and its set-up. */
int  rm_net_host(const RmNetPlayer *own, const RmNetRules *rules);  /* 0, or -1: no network */
int  rm_net_search(const RmNetPlayer *own);
void rm_net_join(const RmNetGame *game);
/* Out of the game, or of the search, and the others hear of it.  Also at the program's end. */
void rm_net_leave(void);
/* Receives, answers and sends: once a frame, whatever the game does (the pause screen's poll calls it: every frame of
   either game asks that). */
void rm_net_step(void);
/* 1: phones that share no network can play too (Bluetooth, Wi-Fi from one to the other). */
int  rm_net_has_near(void);

/* ---- the lobby ---- */
int  rm_net_players(void);
int  rm_net_is_racer(int player);
void rm_net_set_own(const RmNetPlayer *own);    /* its car and set-up; takes back that the player is ready */
void rm_net_set_ready(int ready);
/* The host's: what is raced.  Another choice, and everybody has to be ready anew. */
void rm_net_set_rules(const RmNetRules *rules);
int  rm_net_can_start(void);            /* two or more, and all of them ready, the host too */
void rm_net_start(unsigned seed);
void rm_net_set_loaded(void);           /* this machine is ready for the race's first tick */
void rm_net_set_done(void);             /* and has seen its end */
/* The host's: the race ends here and now for everybody, without a result, and the lobby is open again. */
void rm_net_call_off(void);
int  rm_net_called_off(void);           /* the last race was ended like that */

/* ---- the race's controls ---- */
/* A player's controls in a tick: the N64 controller's buttons in the low 16 bits, the stick's x and then its y, a
   signed byte each, above them.  The four C buttons (the views) stay on the machine: their bits say other things. */
#define RM_NET_GONE    0x0001u          /* from this tick on the player is gone */
#define RM_NET_RESET   0x0002u          /* Reset Car: a press, true for one tick */
#define RM_NET_HORN    0x0004u
#define RM_NET_PRESSES RM_NET_RESET     /* in a guess: not guessed to go on */
enum { RM_NET_INPUTS = 1024 };          /* ticks that are remembered */

/* The controls of this machine's player for the race's ticks up to tick: those that have none yet get input.  The
   first of them gets its presses, the rest what is held. */
void rm_net_input_put(int tick, unsigned input);
/* The best that is known of a player's controls in a tick. */
unsigned rm_net_input_get(int player, int tick);
/* Every player's controls are certain up to here, not including it. */
int  rm_net_input_certain(void);
/* Where the race should be now: the host's tick, as far as a guest can tell.  Below 0: it has not begun. */
double rm_net_race_now(void);
/* The host's race has done its ticks up to here. */
void rm_net_race_set_tick(int tick);
/* The controls of this tick are in: they go out now and not with the next rm_net_step. */
void rm_net_race_send(void);

/* ---- the same race everywhere ---- */
/* Every machine says how its cars stand at some certain ticks, as a number.  The host's is right. */
void rm_net_race_set_hash(int tick, unsigned hash);
/* The host's number for the tick.  Returns whether it is known. */
int  rm_net_race_host_hash(int tick, unsigned *hash);
/* A guest whose cars stand elsewhere asks for the host's; the host is asked for them, and gives them. */
void rm_net_race_ask_state(void);
int  rm_net_race_state_asked(void);
void rm_net_race_give_state(int tick, const void *state, int size);
/* They have come: their tick, and state holds them until the next call; else -1. */
int  rm_net_race_take_state(const void **state, int *size);

#ifdef __cplusplus
}
#endif
#endif
