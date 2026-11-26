/* nplink.c - the link adapter inside the emulator (see nplink.h). */
#include "nplink.h"
#include "../bridge.h"
#include "../chan.h"

#define SERVICE_POLLS 4                /* adapter line polls per game access to port 2 */

static bridge_t br;
static chan_t ch;
static uint8_t console_low;            /* lines the console pulls low: bit 0-3 D0-D3, bit 5 TR, bit 6 TH */
static uint8_t adapter_low;            /* lines the adapter pulls low (link.c's mask): bit 0-3 bus, bit 4 strobe */
static uint32_t now;
static bool ready;

/* the adapter's view: bit 0-3 the bus, bit 4 the console's strobe (its TR) */
static uint8_t hw_read(void *ctx)
{
    (void)ctx;
    const uint8_t bus = (uint8_t)(~(console_low | adapter_low) & 0x0F);
    const uint8_t tr = (console_low & 0x20) ? 0 : 1;
    return (uint8_t)(bus | (tr << 4));
}

static void hw_set(void *ctx, uint8_t low) { (void)ctx; adapter_low = low; }
static bool bridge_out(void *ctx, const uint8_t *f, uint16_t n) { (void)ctx; return chan_from_bridge(&ch, f, n); }

void nplink_init(bool (*out)(void *ctx, const uint8_t *m, uint16_t n), void *ctx)
{
    console_low = adapter_low = 0;
    bridge_init(&br, hw_read, hw_set, 0, bridge_out, 0);
    chan_init(&ch, &br, out, ctx);
    ready = true;
}

/* the console wrote its data or direction register: a line is pulled low when it is an output set to 0 */
void nplink_write(unsigned char data, unsigned char mask)
{
    console_low = (uint8_t)(mask & ~data & 0x7F);
    if (ready) bridge_service(&br, SERVICE_POLLS);
}

/* the console reads port 2: what it sees on the lines it isn't driving itself (the I/O chip mixes in
   the ones it is). TL and TR aren't connected to anything that drives them: high. */
unsigned char nplink_read(void)
{
    if (ready) bridge_service(&br, SERVICE_POLLS);
    const uint8_t bus = (uint8_t)(~adapter_low & 0x0F);
    const uint8_t th = (adapter_low & 0x10) ? 0 : 0x40;
    return (unsigned char)(0x30 | th | bus);
}

void nplink_frame(uint32_t now_ms)
{
    if (!ready) return;
    now = now_ms;
    bridge_service(&br, SERVICE_POLLS);
    bridge_frame(&br);
    chan_tick(&ch, now);
}

void nplink_room(bool in_room, uint16_t epoch, uint32_t now_ms)
{
    if (!ready) return;
    now = now_ms;
    if (in_room) chan_up(&ch, true, epoch, now);
    else if (ch.up) chan_up(&ch, false, 0, now);
}

void nplink_in(const char *sender, const uint8_t *m, uint16_t n)
{
    if (ready) chan_in(&ch, sender, m, n);
}

uint8_t nplink_status(void) { return ready ? bridge_status(&br) : 0; }

#include <stdio.h>
const char *nplink_debug(void)                    /* tests: the adapter's state in one line */
{
    static char s[160];
    snprintf(s, sizeof s, "role %d pres %d peer %d/%d here %d armed %d L.st %d conn %d con_low %02x ad_low %02x q %d chan_up %d peer %d",
             br.role, br.present, br.peer_role, br.peer_present, br.peer_here, br.armed, br.L.state,
             link_connected(&br.L), console_low, adapter_low, br.qn, ch.up, ch.peer);
    return s;
}
