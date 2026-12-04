/* tourney.h - TOURNAMENT: up to 8 saves (people or CPU saves) play head-to-head matches in one mode, as a
 * KNOCKOUT (lose a match and you are out; byes for the top seeds when the bracket isn't full) or a LEAGUE
 * (everyone plays everyone; match wins, then game difference, then games won decide the table). A match
 * is 1 game or the best of 3, 5 or 7. Pure logic (no SGDK): the title draws it, the game reports results.
 * Entrants are numbered 0..n-1 in the order they were entered (that is also the seeding). */
#ifndef TOURNEY_H
#define TOURNEY_H

#include <stdint.h>
#include <stdbool.h>

#define TN_MAX      8
#define TN_MATCHES  28                   /* a league of 8: 8 * 7 / 2 */
#define TN_NONE     0xFF

enum { TN_KNOCKOUT, TN_LEAGUE };

typedef struct {
    uint8_t a, b;                        /* entrants */
    uint8_t wa, wb;                      /* games won */
    uint8_t round;                       /* knockout: 0 = first round; league: the round of the schedule */
    uint8_t slot;                        /* knockout: its pair in the round's bracket */
} tn_match_t;

typedef struct {
    bool     on;                         /* a tournament is running */
    bool     playing;                    /* a game of its current match is on the table */
    uint8_t  mode, format, best_of;
    uint8_t  n, ent[TN_MAX];             /* the entrants' save slots */
    uint8_t  nm, cur;                    /* matches made so far; the one to play (cur == nm: none yet) */
    tn_match_t m[TN_MATCHES];
    /* knockout: the current round's bracket (entrants or TN_NONE for a bye), and who goes through */
    uint8_t  size, round, rounds, round_first;
    uint8_t  bracket[TN_MAX], adv[TN_MAX / 2];
    uint8_t  champion;                   /* entrant, TN_NONE until it is over */
} tourney_t;

typedef struct { uint8_t who, played, won, lost; int8_t gd; uint8_t gw; } tn_row_t;

void tn_start(tourney_t *t, uint8_t mode, uint8_t format, uint8_t best_of, uint8_t n, const uint8_t *slots);
bool tn_over(const tourney_t *t);
bool tn_current(const tourney_t *t, uint8_t *a, uint8_t *b);   /* FALSE when there is nothing left to play */
const tn_match_t *tn_current_match(const tourney_t *t);
uint8_t tn_need(const tourney_t *t);                           /* games to win a match */
bool tn_match_done(const tn_match_t *m, uint8_t need);
/* a game of the current match ended: a_won for its first entrant. TRUE when that finished the match (the
 * next match, a new knockout round or the champion follow) */
bool tn_record(tourney_t *t, bool a_won);
/* the league table (every entrant, best first), or for a knockout the entrants in seed order with their
 * results so far; returns the row count */
uint8_t tn_table(const tourney_t *t, tn_row_t *rows);

extern tourney_t tourney;                /* the one running (title.c sets it up, main.c plays its games) */

#endif
