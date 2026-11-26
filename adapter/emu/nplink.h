/* nplink.h - the Neo-Pool link adapter, built into the emulator: a virtual Pico in the emulated port 2.
 *
 * The real adapter (../pico) watches the console's port 2 lines through GPIO pins; this one watches the
 * emulated I/O chip instead. Everything else is the same code: ../bridge.c plays the other console's part
 * of the game's link protocol (../../src/link.c), and ../chan.c carries its packets to the other adapter
 * (real or virtual) through the message server, which the browser page connects to.
 *
 * The emulated cable: the four data lines are wired-AND between the console and the adapter, the
 * console's TR arrives at the adapter's strobe input, the adapter's strobe arrives at the console's TH.
 * Nobody drives a line high: a line is low if either side pulls it low.
 *
 * The adapter is serviced every time the game touches port 2 (and once a frame), so it answers each
 * strobe straight away: there is no timing to get wrong, unlike on the real hardware. */
#ifndef NPLINK_H
#define NPLINK_H

#include <stdint.h>
#include <stdbool.h>

/* Genesis Plus GX's port B handlers (core/io_ctrl.c, SYSTEM_NPLINK) */
void nplink_write(unsigned char data, unsigned char mask);
unsigned char nplink_read(void);

/* the front end's side */
void nplink_init(bool (*out)(void *ctx, const uint8_t *m, uint16_t n), void *ctx);
void nplink_frame(uint32_t now_ms);                          /* once an emulated frame */
void nplink_room(bool in_room, uint16_t epoch, uint32_t now_ms);   /* paired into a room / out of it */
void nplink_in(const char *sender, const uint8_t *m, uint16_t n);  /* a message from the room */
uint8_t nplink_status(void);           /* bridge_status: 0 no room, 1 waiting for the other adapter,
                                          2 both there, waiting for the consoles, 3 linked */

#endif
