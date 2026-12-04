/* link_md.c - the link cable on controller port 2: the I/O registers (see link.h for the protocol).
 *
 * Port 2 data 0xA10005, control 0xA1000B (a set bit = that line is an output). The data register's
 * output bits are kept at 0, so a line is either an input (pulled up, reads 1) or driven low: nothing is
 * ever driven high. D0-D3 = bits 0-3, TR = bit 5 (our strobe), TH = bit 6 (the other console's strobe). */
#include <genesis.h>
#include "link_md.h"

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

/* The link gets the rest of the frame: from the end of the frame's work to the next vblank, which is where
 * SYS_doVBlankProcess picks up. If the work finished inside the vblank that started this frame (a light screen
 * like the LINK PLAY lobby; a 50 Hz console's vblank is 89 lines, 5.7 ms, against 38 lines on 60 Hz), the link
 * gets that vblank too and then the whole display - before this, it got nothing on such frames and two PAL
 * consoles never connected. vtimer counts vblanks (SGDK's vint): one more than at our last return means this
 * is the frame right after it; more than that, the frame's work ran past a vblank, so we're in a later one
 * and simply carry on to the next vblank as before (no frame is dropped for the link). */
static u32 idle_vt;
static bool idle_vt_ok;

/* Every frame the link also gets at least LINK_MIN_POLLS polls (about 1.5 ms), whatever the time: when a
 * frame's work runs late (a shot's physics) it can end inside a later vblank, where the loops above give the
 * link nothing - on 50 Hz, whose vblank is more than twice as long, that happened on frame after frame of a
 * shot, nothing crossed the cable for LINK_TIMEOUT frames and the link dropped. With the minimum each side
 * answers the other at least once a frame, so a slow shot slows the link down instead of cutting it. */
#define LINK_MIN_POLLS 160

void link_md_idle(void)
{
    if (!active) { idle_vt_ok = FALSE; return; }
    if (!SYS_isPAL()) {                                     /* 60 Hz (NTSC): exactly as it has always been */
        while (!(VDP_STATUS & 8)) link_service(&md_link, 8);   /* bit 3: in vblank */
        return;
    }
    u16 polls = 0;
    if (idle_vt_ok && vtimer == idle_vt + 1)
        while (VDP_STATUS & 8) { link_service(&md_link, 8); polls += 8; }   /* still in this frame's own vblank */
    while (!(VDP_STATUS & 8)) { link_service(&md_link, 8); if (polls < LINK_MIN_POLLS) polls += 8; }  /* bit 3: vblank */
    if (polls < LINK_MIN_POLLS) link_service(&md_link, (u16)(LINK_MIN_POLLS - polls));
    idle_vt = vtimer; idle_vt_ok = TRUE;
}

uint8_t link_md_lines(void) { return md_read(0); }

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
