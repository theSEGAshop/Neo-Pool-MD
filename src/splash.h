/* theSEGAshop boot splash ("Trick Shot"), shown once at power-on / reset before the title.
 * Art, timeline and jingle: tools/gen_splash.py -> res/splash_art.h, res/music/splash.vgm. */
#ifndef SPLASH_H
#define SPLASH_H

/* Plays the splash to the end (about 10.7 s, ending on a black screen) or until Start, A, B or C is
 * pressed, then leaves the VDP in a plain state (no shadow/highlight, plane scrolling, no sprites) for
 * the title. Needs the XGM2 driver loaded (audio_init). Build with -DNP_NOSPLASH to leave it out. */
void splash_run(void);

#endif
