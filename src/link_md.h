/* link_md.h - the link cable on the Mega Drive's controller port 2 (the protocol is in link.h). */
#ifndef LINK_MD_H
#define LINK_MD_H

#include "link.h"
#include "net.h"

extern link_t md_link;
extern net_t md_net;                 /* LINK PLAY (src/net.h) over md_link */
#define NET_STATE_BYTES (sizeof(game_t) + sizeof(table_t) + 1)   /* a resync: game, table, breaker */
extern u8 md_net_stage[];

/* the build's identity for HELLO: a checksum of the ROM's code (up to the linker's _etext), so two
 * consoles only play if they run the same build. Worked out once (a fraction of a second). */
uint32_t link_md_build(void);
void link_md_net_open(bool host);    /* link_md_open + md_net set up and started */

/* Takes port 2 from the pad code (SGDK stops reading it) and lets go of every line. Port 2 stays off after
 * link_md_close: the next game start re-detects the pads (main.c detect_pads -> JOY_init). */
void link_md_open(void);
void link_md_close(void);
bool link_md_active(void);

/* Called once a frame after its work, in place of SYS_doVBlankProcess: with the link open it gets all the time the
 * game doesn't use, up to the next vblank; with it closed this is just SYS_doVBlankProcess. */
void link_md_vblank(void);

/* a moment for the link inside long work (a save): nothing when it is closed */
void link_md_service(void);

/* TRUE when port 2 holds something that answers the TH select line (a pad, mouse, multitap): the link
 * must not run then, as a pad drives its lines high. False for the cable, another console, an empty port. */
bool link_md_device(void);

/* the port's lines as the link sees them: bit 0-3 D0-D3, bit 4 TH (the other console's strobe) */
uint8_t link_md_lines(void);

/* LINE TEST (linetest.h): the six wires on their own, the link stopped. Bits 0-3 D0-D3, 4 TR, 5 TH */
uint8_t link_md_six(void);
void link_md_six_pull(uint8_t low);

#endif
