/* mdmc_proto.h - Mega Drive Media Centre (MDMC) <-> Neo-Pool-MD link adapter (Pico 2 W in port 2).
 * TSS Studios. Shared by the adapter firmware (adapter/radio) and the test bench; the Mega Drive side
 * (md/src/rlink.s, md/inc/rlink.h) uses the same numbers.
 *
 * Wiring and line rules are the Neo-Pool-MD adapter's (adapter/README.md): D0-D3 the data bus, TR the
 * console's strobe (Pico GP6), TH the adapter's strobe (Pico GP7). The Mega Drive is always the master and
 * every move on the bus is clocked by it, exactly as in the Doom demo's link (neo-pool-md-doom):
 *
 *  1. COMMAND  MD -> Pico, 16 nibbles (8 bytes), high nibble first, full handshake per nibble:
 *              MD puts the nibble on D0-D3 (TR high), pulls TR low; the Pico samples and pulls TH low;
 *              MD raises TR; the Pico raises TH.
 *  2. TURN     MD lets go of D0-D3, then pulls TR low. Only then does the Pico drive D0-D3 and pull TH low.
 *  3. STREAM   every TR edge (falling and rising) moves on one nibble, high nibble of each byte first:
 *              MDMC_HDR_BYTES header bytes, then the audio bytes, then the message bytes, then padding up to
 *              a multiple of 4 bytes (the adapter sends whole 32-bit words).
 *  4. END      one more falling TR edge: the Pico lets go of D0-D3 and raises TH; the MD raises TR.
 *
 * Finding each other: the adapter normally runs the Neo-Pool link (bridge.c), which never answers a TR
 * strobe while it isn't linked. MDMC sends MDMC_CMD_HELLO ("MDMC", version, flags) until it gets an answer.
 * The adapter's bridge loop recognises the first 8 nibbles ("MDMC") by itself, switches to radio mode and
 * answers the next HELLO properly. No command from the console for MDMC_IDLE_MS: back to the Neo-Pool link. */
#ifndef MDMC_PROTO_H
#define MDMC_PROTO_H

#define MDMC_VERSION        2

/* command byte 0 */
#define MDMC_CMD_HELLO      0x4D    /* 'M' 'D' 'M' 'C' version flags 0 0 */
#define MDMC_CMD_FRAME      0xA5    /* A5 want/2 volume flags|n up0 up1 up2 up3 */
/* FRAME byte 1: audio bytes wanted / 2 (0..255); byte 2: volume 0..16; byte 3: bits 0-2 up-message bytes in
   bytes 4-7 (0..4), bit 4 PAL (50 Hz: 312 samples a frame), bit 5 paused (send no audio) */
#define MDMC_F_PAL          0x10
#define MDMC_F_PAUSE        0x20
/* HELLO byte 5 flags: bit 4 PAL, as above */

/* stream header */
#define MDMC_HDR_BYTES      8
#define MDMC_MAGIC          0xD1
/* [0] MDMC_MAGIC [1] state (MDMC_ST_*) [2] audio bytes lo [3] audio bytes hi [4] message bytes
   [5] the adapter's audio buffer, 0..255 (full) [6] sum of the audio bytes (mod 256)
   [7] check: sum of [0..6] ^ 0x5A */
#define MDMC_AUDIO_MAX      510
#define MDMC_MSG_MAX        60

/* adapter states (header byte 1, low nibble; high nibble: detail, e.g. the error code) */
#define MDMC_ST_BOOT        0       /* starting up */
#define MDMC_ST_NOCFG       1       /* no Wi-Fi settings on the adapter */
#define MDMC_ST_WIFI        2       /* joining the Wi-Fi */
#define MDMC_ST_READY       3       /* Wi-Fi up, nothing playing */
#define MDMC_ST_CONNECT     4       /* connecting to a station */
#define MDMC_ST_BUFFER      5       /* connected, filling the buffer */
#define MDMC_ST_PLAY        6       /* playing */
#define MDMC_ST_ERROR       7       /* the station failed (detail: MDMC_ERR_*); a message 'R' says more */
#define MDMC_ST_NORADIO     8       /* this adapter can't play radio (original Pico W) */

#define MDMC_ERR_DNS        1
#define MDMC_ERR_CONNECT    2
#define MDMC_ERR_HTTP       3       /* not 200, or too many redirects */
#define MDMC_ERR_HTTPS      4       /* the station only offers https */
#define MDMC_ERR_FORMAT     5       /* not MP3 (AAC, Ogg, HLS ...) */
#define MDMC_ERR_LOST       6       /* the stream stopped */
#define MDMC_ERR_DIR        7       /* the station directory didn't answer */

/* messages, both ways: [length (type + payload bytes)] [type] [payload]. Up = MD -> adapter (4 bytes a frame),
   down = adapter -> MD (up to MDMC_MSG_MAX bytes a frame). Text is plain ASCII (the adapter folds accents). */
/* up */
#define MDMC_UP_QUERY       'Q'     /* kind page [arg text]: ask for a list page (MDMC_LIST_*) */
#define MDMC_UP_PLAY        'P'     /* index: play entry `index` of the last list of stations */
#define MDMC_UP_PLAYUUID    'U'     /* uuid text (36): play a station by its directory id (favourites) */
#define MDMC_UP_STOP        'X'
#define MDMC_UP_GETUUID     'G'     /* index: the directory id of entry `index` of the last list (for favourites) */
#define MDMC_UP_INFO        'I'     /* send 'W' (Wi-Fi name, address, firmware) */
#define MDMC_UP_STATS       'S'     /* 9 x u16 (high byte first): V-Ints, link calls, good transfers, underruns,
                                       link errors (no answer, no data, no end, bad header), lowest ring fill,
                                       audio lots dropped (bad sum) */
/* down */
#define MDMC_DN_LIST        'L'     /* kind page count more: a list page begins (count entries 'E' follow) */
#define MDMC_DN_ENTRY       'E'     /* index kbps/8 cc0 cc1 text: one entry (stations: name; tags/countries: name,
                                       cc0/cc1 the country code, kbps/8 = 0, the station count in text after a '|') */
#define MDMC_DN_TITLE       'N'     /* now playing text (the stream's StreamTitle) */
#define MDMC_DN_STATION     'O'     /* the station's name */
#define MDMC_DN_ERROR       'R'     /* error code, text */
#define MDMC_DN_UUID        'u'     /* index uuid text */
#define MDMC_DN_INFO        'W'     /* text: "SSID|IP|FIRMWARE" */

/* list kinds */
#define MDMC_LIST_TOP       0       /* most listened stations */
#define MDMC_LIST_TAGS      1       /* genres */
#define MDMC_LIST_COUNTRIES 2
#define MDMC_LIST_BYTAG     3       /* stations with arg as a genre */
#define MDMC_LIST_BYCOUNTRY 4       /* stations with arg as the country code */
#define MDMC_LIST_SEARCH    5       /* stations whose name has arg in it */
#define MDMC_PAGE           10      /* entries a page */

#define MDMC_IDLE_MS        3000    /* no command for this long: the adapter goes back to the Neo-Pool link */

static inline unsigned char mdmc_check(const unsigned char *h)
{
    unsigned s = 0;
    for (int i = 0; i < 7; i++) s += h[i];
    return (unsigned char)((s ^ 0x5A) & 0xFF);
}

#endif
