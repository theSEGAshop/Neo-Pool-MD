/* radio_link.c - the adapter's side of the MDMC link (see radio_link.h). TSS Studios. */
#include <string.h>
#include "radio_link.h"
#if PICO_ON_DEVICE
#include "pico.h"
#define RLK_FAST(f) __not_in_flash_func(f)       /* run from RAM: the answer is built inside the link interrupt */
#else
#define RLK_FAST(f) f
#endif

rlk_t rlk;
pcm_ring_t pcm;
volatile uint8_t pcm_flush_req;

/* ---- queues: one writer, one reader each ---- */
#define UPB 512                          /* up-message bytes, as they arrive (4 a frame) */
static uint8_t up_raw[UPB]; static volatile uint32_t up_rw, up_rr;
#define DNB 2048                         /* down-message bytes, framed */
static uint8_t dn[DNB]; static volatile uint32_t dn_w, dn_r, dn_clear_to; static volatile uint8_t dn_clear_req;

#if defined(__arm__)
#define BARRIER() __asm volatile ("dmb" ::: "memory")
#else
#define BARRIER() __sync_synchronize()
#endif

void pcm_clear(void) { pcm.r = pcm.w; }

void rlk_init(void)
{
    memset((void *)&rlk, 0, sizeof rlk);
    rlk.volume = 12;
    up_rw = up_rr = 0;
    dn_w = dn_r = dn_clear_to = 0; dn_clear_req = 0;
    pcm.w = pcm.r = 0;
}


uint16_t rlk_down_room(void) { return (uint16_t)(DNB - 1 - (dn_w - dn_r)); }

bool rlk_down_put(uint8_t type, const uint8_t *p, uint8_t n)
{
    if (n > 250) n = 250;
    if ((uint32_t)n + 2 > rlk_down_room()) return false;
    uint32_t w = dn_w;
    dn[w++ % DNB] = (uint8_t)(n + 1);
    dn[w++ % DNB] = type;
    for (uint8_t i = 0; i < n; i++) dn[w++ % DNB] = p[i];
    BARRIER();
    dn_w = w;
    return true;
}

bool rlk_down_text(uint8_t type, const uint8_t *pre, uint8_t npre, const char *s)
{
    uint8_t b[250];
    uint8_t n = 0;
    for (uint8_t i = 0; i < npre && n < sizeof b; i++) b[n++] = pre[i];
    while (*s && n < sizeof b) b[n++] = (uint8_t)*s++;
    return rlk_down_put(type, b, n);
}

void rlk_down_clear(void) { dn_clear_to = dn_w; BARRIER(); dn_clear_req = 1; }   /* drops what was queued up to now */

int rlk_up_get(uint8_t *type, uint8_t *p)
{
    const uint32_t r = up_rr, have = up_rw - r;
    if (!have) return -1;
    BARRIER();
    const uint8_t len = up_raw[r % UPB];
    if (len == 0) { up_rr = r + 1; return -1; }       /* never sent by the console: skip it */
    if (have < (uint32_t)len + 1) return -1;          /* not all there yet */
    *type = up_raw[(r + 1) % UPB];
    for (uint8_t i = 1; i < len; i++) p[i - 1] = up_raw[(r + 1 + i) % UPB];
    BARRIER();
    up_rr = r + 1 + len;
    return len - 1;
}

static void RLK_FAST(hdr)(uint8_t *out, uint16_t na, uint8_t nm, uint8_t asum)
{
    uint32_t fill = pcm_fill();
    out[0] = MDMC_MAGIC;
    out[1] = (uint8_t)((rlk.state & 15) | (rlk.detail << 4));
    out[2] = (uint8_t)na;
    out[3] = (uint8_t)(na >> 8);
    out[4] = nm;
    out[5] = (uint8_t)(fill * 255 / PCM_RING);
    out[6] = asum;                                 /* the audio bytes' sum: the console drops a damaged lot */
    out[7] = mdmc_check(out);
}

uint16_t RLK_FAST(rlk_command)(const uint8_t cmd[8], uint8_t *out, uint32_t now_ms)
{
    uint16_t na = 0;
    uint8_t nm = 0, asum = 0;
    if (dn_clear_req) { if ((int32_t)(dn_clear_to - dn_r) > 0) dn_r = dn_clear_to; dn_clear_req = 0; }
    if (pcm_flush_req) { pcm.r = pcm.w; pcm_flush_req = 0; }

    if (cmd[0] == 'M' && cmd[1] == 'D' && cmd[2] == 'M' && cmd[3] == 'C') {
        rlk.hellos++;
        rlk.pal = (cmd[5] & MDMC_F_PAL) ? 1 : 0;
        rlk.last_ms = now_ms;
    } else if (cmd[0] == MDMC_CMD_FRAME) {
        rlk.commands++;
        rlk.last_ms = now_ms;
        rlk.pal = (cmd[3] & MDMC_F_PAL) ? 1 : 0;
        rlk.paused = (cmd[3] & MDMC_F_PAUSE) ? 1 : 0;
        rlk.volume = cmd[2] > 16 ? 16 : cmd[2];
        /* up-message bytes */
        const uint8_t nu = cmd[3] & 7;
        for (uint8_t i = 0; i < nu && i < 4; i++) {
            if (up_rw - up_rr < UPB) { up_raw[up_rw % UPB] = cmd[4 + i]; BARRIER(); up_rw++; }
        }
        /* audio */
        uint16_t want = (uint16_t)(cmd[1] * 2);
        if (want > MDMC_AUDIO_MAX) want = MDMC_AUDIO_MAX;
        if (rlk.state == MDMC_ST_PLAY && !rlk.paused) {
            uint32_t have = pcm_fill();
            na = (uint16_t)(have < want ? have : want);
            uint32_t r = pcm.r;
            for (uint16_t i = 0; i < na; i++) { const uint8_t b = pcm.b[(r + i) % PCM_RING]; out[MDMC_HDR_BYTES + i] = b; asum = (uint8_t)(asum + b); }
            BARRIER();
            pcm.r = r + na;
            rlk.audio_bytes += na;
        }
    } else {
        rlk.bad++;
    }
    /* messages: whole bytes from the down queue, up to MDMC_MSG_MAX */
    {
        uint32_t r = dn_r, have = dn_w - r;
        BARRIER();
        nm = (uint8_t)(have < MDMC_MSG_MAX ? have : MDMC_MSG_MAX);
        for (uint8_t i = 0; i < nm; i++) out[MDMC_HDR_BYTES + na + i] = dn[(r + i) % DNB];
        dn_r = r + nm;
    }
    hdr(out, na, nm, asum);
    uint16_t len = (uint16_t)(MDMC_HDR_BYTES + na + nm);
    while (len & 3) out[len++] = 0;
    return len;
}
