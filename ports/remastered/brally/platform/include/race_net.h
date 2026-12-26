/* race_net.h: a race with other machines (race_net.c). */
#ifndef RACE_NET_H
#define RACE_NET_H
#ifdef __cplusplus
extern "C" {
#endif
struct BrDriverCar;

/* ---- the race's life (race_handoff.c) ---- */
void br_net_begin(void);        /* before the race step's first frame: the lobby's race */
void br_net_end(void);
int  br_net_on(void);           /* the race that runs is one */
int  br_net_left(void);         /* it ended without a result: called off, or the others are gone */
void br_net_held_frame(void);   /* a frame of the pause screen: the race goes on under it, this car hands off */
int  br_net_tick_ms(int ms);    /* the tick clock's period, a little shorter or longer for a guest that is behind or ahead */
int  br_net_tick_whole(int per);        /* the tick that is driven is a multiple of per */
int  br_net_player(int car);    /* the lobby's player who drives a car */

/* ---- its set-up (BrRaceStep's first frame) ---- */
int  br_net_cars(void);
int  br_net_car(int i);         /* Boss Rally's car (host_race.h) */
int  br_net_me(void);           /* this machine's */
void br_net_setup(int i, int *handling, int *automatic, int *tires, int *suspension);
void br_net_paint(void);        /* the cars' colours and names, over the reset's */

/* ---- its frames (BrRaceStep) ---- */
/* The cars' part of a frame: goes back over what was guessed wrong, and on by as many ticks as are due. */
void br_net_frame(void);
/* The copy that is drawn of a car: eased over a correction's move. */
void br_net_show(struct BrDriverCar *out, int i);

/* ---- its ticks ---- */
/* race_pads.c: this player's controls; gas and brake 0..1 */
void br_net_pad(unsigned buttons, int x, int y, float gas, float brake, int horn, int reset);
void br_net_view_next(void);    /* Change View */
void br_net_pad_mode(const void *car);  /* the car's player's kind of controls (BrCtlInputApply) */
float br_net_brake(const void *car);     /* how far its brake is down, 0..1 */
int  br_net_reset_take(const void *car);
int  br_net_horn(const void *car);
int  br_net_catch_up(void);     /* the cars behind get more power */
int  br_net_own(const void *car);       /* 1: this machine's car */
int  br_net_again(void);        /* this tick was driven before: no sounds, no shakes */
int  br_net_pad_slot(const void *car);  /* the pad that rumbles for a car: 0, or 99, none; without a network race its number */

/* sine, cosine and power of the race's own, the same bits on every machine */
double br_net_sin(double x);
double br_net_cos(double x);
double br_net_pow(double x, double y);
#ifdef __cplusplus
}
#endif
#endif
