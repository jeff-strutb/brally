/* pause.h: the app's pause screen (pause.c), over either game: Top Gear Rally's
 * menus or a race in Boss Rally's engine.  Escape or a controller's Menu
 * button opens it anywhere and shuts it; the game it is over is held while it
 * is open (its own pause is not used), the picture standing blurred behind it
 * (overlay.h).
 *
 * The game in front asks each frame (rm_pause_poll) and, while it answers 1,
 * holds: each of its frames is then rm_pause_frame and the overlay presented
 * by its renderer, until rm_pause_frame answers 0. */
#ifndef RM_PAUSE_H
#define RM_PAUSE_H

enum { RM_PAUSE_MENUS, RM_PAUSE_RACE };

/* asked each frame by the game in front (where: RM_PAUSE_*): 1 when the screen
 * is open (a press of Escape or Menu since the last ask opens it) */
int  rm_pause_poll(int where);
/* one frame of the open screen: its input taken, its panel drawn when it
 * changed; 0 once it has shut (the game goes on) */
int  rm_pause_frame(void);
int  rm_pause_take(void);       /* Escape pressed, not yet answered: taken (a demo leaves on it) */
int  rm_pause_open(void);
/* a tap at u, v of the area the games are drawn in, while the screen is open: the
   row there is chosen, a value stepped or a volume set where it lands */
void rm_pause_touch(float u, float v);
void rm_pause_shut(void);       /* shuts it (a network race under it has ended) */

/* the app's events (mux.c): 1 when the screen takes the event (open, or
 * Escape that opens it), so the game does not see it */
struct host_event;
int  rm_pause_event(const struct host_event *e);

/* the race's end from the pause screen (race_handoff.c): left, or run again
 * from the start with the same settings */
void br_race_quit(void);
void br_race_restart(void);

#endif
