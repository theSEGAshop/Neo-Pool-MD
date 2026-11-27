/* mini.h - the pause menu's mini games (platform independent, integer maths only, deterministic).
 *
 * Every mini game is played on the real pool physics with the game's own balls, in rounds that suit the
 * link cable and online play: in each round the players who must move "commit" a shot (an aim, a power
 * and one small option) and, once every one of them has committed, the shots are played out at the same
 * moment and the table rolls until it stops. Nothing that happens depends on when a commit was made, only
 * on what it was, so two consoles that apply the same commits in the same order stay identical - the same
 * lockstep as the pool game (src/net.h). Commits are made in seat order (mini_next_seat), so the consoles
 * never race each other to make the next one.
 *
 *   SIM games  every player still in shoots at once (sumo, bullseye, zombies...)
 *   TURN games one player at a time (bowling, curling, trick shots...)
 *
 * Seats 0-3; each seat shoots its own ball (seat s: ball s+1, the numbered set's yellow, blue, red and
 * purple) unless the game hands it the cue ball. The front end (main.c, mini_md.inc) does the drawing, the
 * pads, the CPU's timing and the link; this file is the rules, the scoring and the CPU's choices. */
#ifndef MINI_H
#define MINI_H

#include <stdint.h>
#include <stdbool.h>
#include "physics.h"

#define MG_SEATS     4
#define MG_POWER_MAX 255

enum {
    MG_SUMO, MG_BULLSEYE, MG_LAG, MG_CHICKEN, MG_HUNGRY, MG_BOWLING, MG_GOLF, MG_POTATO, MG_ZOMBIES,
    MG_BREAK, MG_POCKET, MG_TRICK, MG_CURLING, MG_HILL, MG_CUSHION, MG_LADDER, MG_MINES, MG_POTLUCK,
    MG_CANNON, MG_JACK, MG_COUNT
};

enum { MP_IDLE, MP_AIM, MP_ROLL, MP_RESULT, MP_OVER };
enum { MU_SHOT, MU_POCKET, MU_CALL };            /* what a commit holds: aim + power; a pocket; aim + power + a call */

/* per-seat flags */
#define MF_OUT    1        /* out of this round (sumo, potato with no lives...) */
#define MF_ZOMBIE 2
#define MF_DONE   4        /* golf: holed; lag: bust */
#define MF_FOOT   8        /* lag / chicken: reached the foot cushion */
#define MF_BAD    16       /* lag: back onto the head cushion; mines: blown up */

typedef struct { uint16_t aim; uint8_t power, opt; } mg_commit_t;   /* aim: 0..16383 (fineaim.h), power 0..255 */

typedef struct {
    uint8_t  game, in_mask, phase, over;
    uint8_t  round, rounds, turn, sub;
    uint8_t  need, done;                 /* seats that must commit now; ...that have */
    uint8_t  shots, after;               /* shots in this round; what mini_next does (internal) */
    int8_t   winner;                     /* game over: the winning seat, -1 a draw */
    uint8_t  win_mask;
    uint8_t  ball[MG_SEATS];             /* the ball each seat shoots (0xFF none) */
    uint8_t  flags[MG_SEATS];
    int16_t  score[MG_SEATS];
    int16_t  aux[MG_SEATS];              /* lives, strokes on this hole, rungs this turn, calls... */
    mg_commit_t c[MG_SEATS];
    int16_t  tx, ty;                     /* target point in table pixels (-1 none): bullseye, jack, house... */
    uint8_t  tr;                         /* its radius in pixels */
    int8_t   hole;                       /* golf/ladder/trick: the pocket; potato: the seat holding the bomb */
    uint8_t  fuse, layout;
    uint8_t  cush[MG_SEATS];             /* cushion call: cushions so far this roll */
    int8_t   sgn[MG_SEATS];              /* cushion call: the ball's velocity signs last step */
    uint16_t touch;                      /* contacts this roll (cannon: what the shooter's ball touched) */
    uint16_t pins;                       /* bowling: pins standing; mines: the mines; trick: the targets */
    uint16_t frames;                     /* frames this roll has run (a safety stop) */
    int16_t  sx[NUM_BALLS], sy[NUM_BALLS];   /* every ball's position when the roll began, px */
    uint32_t rng;
} mg_t;

/* the game list (name for menus, three short lines of rules) */
const char *mini_name(int g);
const char *mini_rules(int g, int line);    /* line 0..2, at most 36 characters */
bool mini_turn_based(int g);
uint8_t mini_input(const mg_t *m);           /* MU_* for the next commit */

/* names for the messages (the front end's seat names; not part of the game's state) */
void mini_set_names(const char *const names[MG_SEATS]);
extern char mini_msg[41];                   /* the latest message (a round's result, whose turn...) */
extern uint16_t mini_msg_serial;            /* bumped when it changes */
extern uint8_t mini_sound;                  /* the last roll's sound: 0 none, 1 good news, 2 bad (a BOOM, a scratch...) */

/* play */
void mini_start(mg_t *m, table_t *t, int game, uint8_t in_mask, uint32_t seed);
int  mini_next_seat(const mg_t *m);         /* the seat whose commit comes next, -1 none */
void mini_default_commit(const mg_t *m, const table_t *t, int seat, mg_commit_t *c);   /* where a player's aim starts */
bool mini_commit(mg_t *m, table_t *t, int seat, const mg_commit_t *c);   /* TRUE: every shot is in, the table rolls */
bool mini_step(mg_t *m, table_t *t);        /* one frame of the roll; TRUE when it has settled (MP_RESULT) */
void mini_next(mg_t *m, table_t *t);        /* after the result: the next shot, round or the end (MP_OVER) */
uint32_t mini_hash(const mg_t *m, const table_t *t);
fx mini_speed(uint8_t power);               /* a commit's power as the ball's speed */

/* what to draw besides the balls: target rings, owned pockets, the golf hole... */
enum { MK_RING, MK_SPOT, MK_POCKET, MK_DANGER };
typedef struct { uint8_t kind, seat; int16_t x, y; uint8_t r; } mg_mark_t;
int  mini_marks(const mg_t *m, const table_t *t, mg_mark_t *out, int max);
void mini_seat_text(const mg_t *m, int seat, char *buf, int n);   /* the seat's score as the HUD shows it */
void mini_result_text(const mg_t *m, char *buf, int n);           /* the final line: who won */
int  mini_rank(const mg_t *m, uint8_t *order);                   /* seats in play, best first; returns how many */
bool mini_low_wins(int g);

/* the computer: a commit for the seat (level 0 beginner .. 3 pro). Bounded work: a few hundred loop steps. */
void mini_cpu(const mg_t *m, const table_t *t, int seat, int level, uint32_t *rng, mg_commit_t *c);

#endif
