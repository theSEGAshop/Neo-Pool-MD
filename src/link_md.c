/* link_md.c - the link cable on controller port 2: the I/O registers (see link.h for the protocol).
 *
 * Port 2 data 0xA10005, control 0xA1000B (a set bit = that line is an output). The data register's
 * output bits are kept at 0, so a line is either an input (pulled up, reads 1) or driven low: nothing is
 * ever driven high. D0-D3 = bits 0-3, TR = bit 5 (our strobe), TH = bit 6 (the other console's strobe). */
#include <genesis.h>
#include "link_md.h"
#include "linkdbg.h"

#define P2_DATA (*(volatile u8 *)0xA10005)
#define P2_CTRL (*(volatile u8 *)0xA1000B)
#define VDP_STATUS (*(volatile u16 *)0xC00004)

link_t md_link;
net_t md_net;
u8 md_net_stage[NET_STATE_BYTES];
static bool active;

static uint8_t md_read(void *ctx)
{
    (void)ctx;
    const u8 v = P2_DATA;
    return (uint8_t)((v & 0x0F) | ((v & 0x40) ? 0x10 : 0));
}

static void md_set(void *ctx, uint8_t low)
{
    (void)ctx;
    P2_CTRL = (u8)((low & 0x0F) | ((low & 0x10) ? 0x20 : 0));
}

void link_md_open(void)
{
    JOY_setSupport(PORT_2, JOY_SUPPORT_OFF);         /* SGDK leaves the port alone from now on */
    P2_DATA = 0;
    P2_CTRL = 0;                                       /* every line an input */
    link_init(&md_link, md_read, md_set, 0);
    active = TRUE;
}

void link_md_close(void)
{
    link_stop(&md_link);
    P2_CTRL = 0;
    active = FALSE;
}

bool link_md_active(void) { return active; }

/* The end of every frame: the link gets all the time until the next vblank, then SGDK's vblank work (DMA,
 * palettes, pads) starts. Called instead of SYS_doVBlankProcess, which does this when the link is closed.
 *
 * SYS_doVBlankProcess waits for the START of a vblank: called inside one, it sits out the rest of it and the whole
 * display after it. The link used to be serviced first, up to the vblank, and that call then cost LINK PLAY every
 * other frame (30 a second, not 60). Worse, a frame whose work ended inside a vblank (a heavy one, such as drawing
 * the other player's aim line) got no link time at all and then did nothing for a whole display; 30 of those in a
 * row and the link dropped (V1.1.0 and before). So now:
 *   - work that ends inside a vblank: the link gets the rest of it and the display after it, the time SGDK would
 *     have spent waiting. The picture comes out exactly when it did before;
 *   - at the vblank the work starts straight away (ON_VBLANK: we're at its start), so no frame is lost;
 *   - the link stops a few lines early (LINK_LAST_LINE), so a move that takes long never eats into the vblank;
 *   - a frame that ends just before the vblank leaves the link next to nothing: three of those in a row and it
 *     gets one whole display. The link always moves, however busy the game is. */
#define VDP_VCOUNT (*(volatile u8 *)0xC00008)
#define LINK_LAST_LINE 208                             /* of 224 */
#define LINK_MIN_POLLS 64

void link_md_vblank(void)
{
    static u8 thin;                                    /* frames in a row with hardly any link time */
    if (!active) { thin = 0; SYS_doVBlankProcess(); return; }
#ifdef NP_LINKDBG
    ld_frame_end();
    if (md_link.state != LK_OFF && (P2_CTRL & 0x7F) != ((md_link.low & 0x0F) | ((md_link.low & 0x10) ? 0x20 : 0))) ld.stomp++;
#endif
    u16 polls = 0;
    for (;;) {
        while (VDP_STATUS & 8) { link_service(&md_link, 4); polls += 4; }          /* bit 3: in vblank */
        while (!(VDP_STATUS & 8)) if (VDP_VCOUNT < LINK_LAST_LINE) { link_service(&md_link, 4); polls += 4; }
        if (polls >= LINK_MIN_POLLS) { thin = 0; break; }
        if (++thin < 3) break;
    }
    SYS_doVBlankProcessEx(ON_VBLANK);
#ifdef NP_LINKDBG
    ld_frame_start();
#endif
}

void link_md_service(void) { if (active) link_service(&md_link, 4); }

uint8_t link_md_lines(void) { return md_read(0); }

uint8_t link_md_six(void)
{
    const u8 v = P2_DATA;
    return (uint8_t)((v & 0x0F) | ((v & 0x60) >> 1));
}
void link_md_six_pull(uint8_t low) { P2_DATA = 0; P2_CTRL = (u8)((low & 0x0F) | ((low & 0x30) << 1)); }

extern char _etext[];                                  /* the linker's end of the code */

/* The build id: a checksum of the code, so two consoles with different builds of the game refuse to
 * play each other (they would drift apart). Fletcher-style sums over the code's long words: no
 * multiplies (libgcc's __mulsi3 made the first version take 6 seconds on a 68000), about half a second
 * for 500 KB. main.c works it out once at power-on, before the splash, so LINK PLAY opens at once. */
uint32_t link_md_build(void)
{
    static uint32_t id;
    if (id) return id;
    const volatile u32 *p = (const volatile u32 *)0x000200, *end = (const volatile u32 *)((u32)_etext & ~3u);
    uint32_t a = 1, b = 0;
    while (p + 4 <= end) {
        a += p[0]; b += a; a += p[1]; b += a; a += p[2]; b += a; a += p[3]; b += a;
        p += 4;
    }
    while (p < end) { a += *p++; b += a; }
    const uint32_t h = b ^ ((a << 16) | (a >> 16));
    id = h ? h : 1;
    return id;
}

void link_md_net_open(bool host)
{
    link_md_open();
    net_init(&md_net, &md_link, link_md_build(), md_net_stage, (u16)NET_STATE_BYTES);
    net_open(&md_net, host);
}

/* Is something in port 2 that answers the TH select line (a pad, 6-button pad, mouse, multitap...)? The
 * cable, another console, an empty port and a link adapter don't: their lines read the same with TH high
 * and low. A pad drives its lines high, so the link must never pull them low while one is plugged in.
 * Our link lines are let go for the check (a few microseconds) and put back as they were. Only called
 * while not connected, when the other console isn't driving its strobe. */
bool link_md_device(void)
{
    u8 answers = 0;
    for (u8 k = 0; k < 2; k++) {                       /* twice: the other console may change a line mid-check */
        P2_DATA = 0x40; P2_CTRL = 0x40;                /* TH an output, high; everything else an input */
        for (volatile u8 w = 0; w < 4; w++) ;
        const u8 hi = (u8)(P2_DATA & 0x0F);
        P2_DATA = 0x00;                                /* TH low */
        for (volatile u8 w = 0; w < 4; w++) ;
        const u8 lo = (u8)(P2_DATA & 0x0F);
        P2_CTRL = 0x00;                                /* TH back to an input */
        if (hi != lo) answers++;
    }
    md_set(0, md_link.low);                            /* the link's lines as they were */
    return answers == 2;
}
