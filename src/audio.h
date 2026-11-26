/* Sound effects and music (SGDK XGM2 driver). The Neo Geo original had no sound (it shipped
 * ngdevkit's empty sound driver), so these hooks are new: menu, shot, physics contacts read from the
 * table each frame (the core itself is untouched), pockets, fouls and the end of a frame. */
#ifndef AUDIO_H
#define AUDIO_H

#include "physics.h"

#include "stats.h"                         /* music_cfg_t: the music settings live in the save */

enum { UI_MOVE, UI_CHANGE, UI_SELECT };

void audio_init(void);
void audio_bind(music_cfg_t *m);            /* after save_load(): the settings to follow (NULL: defaults) */
void audio_frame(void);                     /* once per game frame: timers, ducking, the play timer */

void music_title(void);                     /* keeps the music going (starts a song if it is on and silent) */
void music_game(void);                      /* the same, entering a game: the music carries on */
void music_apply(void);                     /* after changing the volume: applies it (OFF stops, ON starts) */
void music_play(u8 id);                     /* play this song now (library preview); its turn starts over */
u8 music_now(void);                         /* the song playing, 0xFF when silent */

/* the library: songs 0..lib_count()-1, each in one genre */
u8 lib_count(void);
u8 lib_genres(void);
const char *lib_genre_name(u8 g);
u8 lib_in_genre(u8 g, u8 *ids);             /* how many songs genre g has; their numbers into ids (may be NULL) */
const char *lib_name(u8 id);
u8 lib_genre_of(u8 id);
bool lib_on(u8 id);
void lib_toggle(u8 id);                     /* on <-> off (the save is written by the caller) */

void sfx_ui(u8 kind);
void sfx_cue(fx power);                     /* power 0..FX_ONE */
void sfx_foul(void);
void sfx_win(void);

/* Contacts: snapshot the velocities before the physics step, then compare after it. */
void sfx_physics_before(const table_t *t);
void sfx_physics_after(const table_t *t);

#endif
