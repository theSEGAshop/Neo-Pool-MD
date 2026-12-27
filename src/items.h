/* items.h - rewards from neo-pool-md-link: table colours, skins, cues and carpets (platform independent).
 *
 * THE STORE. Items live in the cartridge's save memory after the two save banks (stats.h), from
 * ITEM_SRAM_BASE: 24 KB on a 32 KB cartridge (8 KB on a 16 KB one; none on an 8 KB one: items_open checks
 * by looking for the memory repeating itself, before writing anything). Each item is kept once, with a
 * bit for every save that owns it (bit = save slot); a save that is erased drops its bits and an item
 * nobody owns any more is removed.
 *
 *   [ 'N' 'P' 'I' 1 ][count][0][used hi][used lo]                   the store's header (8 bytes)
 *   [id][type][owners hi][lo][len hi][lo][sum hi][lo][name 16]       each item: 24 bytes, then len bytes
 *   sum: Fletcher-16 of the data
 *
 * ITEM DATA (tools/gen_items.py makes it, from the game's own art):
 *   IT_TABLE / IT_SKIN / IT_CARPET  a patch for the table screen:
 *       [ITEM_ART_VERSION][ncol]{[PAL0 index][colour hi][lo]}*ncol
 *       [ntiles]{32 bytes of tile}*ntiles [ncells hi][lo]{[cell hi][lo][tile]}*ncells   (cell = y*40 + x on BG_A)
 *   IT_CUE  27 tiles x 32 bytes, res/cue.png's layout (3 pieces x 9 angles), PAL2 colours
 * A table colour or skin goes with the table; a carpet with the carpet; they mix freely.
 *
 * THE LINK (Options > REWARDS): the console opens the link as JOIN; the link page joins the console's
 * adapter in a room of its own and plays the other side. Packets (link.h, up to 48 bytes):
 *   console -> page   'H' [1][art][saves][free hi][lo][store ok]   hello
 *                     'P' [slot][kind | 0x80 master][name 8] 13 x u16 stats [owned lo 4][owned hi 4]
 *                     'Z'                                            every save sent
 *                     'R' [id][r]  answer to 'I': 0 send it, 1 already kept (this save added), 2 no room, 3 not for this game
 *                     'K' [id][k]  after 'E': 0 kept, 1 damaged, 2 no room
 *   page -> console   'I' [id][type][slot][len hi][lo][name 16]   an item for a save
 *                     'C' [id][off hi][lo][up to 44 data bytes]
 *                     'E' [id][sum hi][lo]
 *                     'Q'                                            all done
 * The 13 stats (u16, high byte first): games played, won, best winning streak, best run, break-and-runs,
 * games won on the break, CPU levels beaten (bit per level), modes played (bit per mode), link games,
 * link wins, safeties, longest pot (1/16 px), hours at the table. */
#ifndef ITEMS_H
#define ITEMS_H

#include <stdint.h>
#include <stdbool.h>
#include "stats.h"

#define ITEM_ART_VERSION 1
#define ITEM_SRAM_BASE   0x2000
#define ITEM_MAX         40
#define ITEM_DATA_MAX    3072
#define ITEM_NAME        16
#define ITEM_HDR         24
#define ITEM_STATS       13

enum { IT_NONE, IT_TABLE, IT_SKIN, IT_CUE, IT_CARPET };
enum { IP_STORED, IP_HAD, IP_FULL, IP_BAD };

typedef struct { uint8_t id, type; uint16_t owners, len, sum, off; char name[ITEM_NAME + 1]; } item_t;

bool items_open(void);                    /* checks the memory and reads the store; false: no room for items */
bool items_ok(void);
uint16_t items_free(void);                /* bytes left */
int  items_count(void);
const item_t *items_at(int k);
const item_t *items_get(uint8_t id);      /* NULL: not kept */
bool items_owned(uint8_t id, uint8_t slot);
void items_owned_mask(uint8_t slot, uint32_t *lo, uint32_t *hi);
/* the next item of `type` the save owns after `id` (0 = the game's own look), going `dir` (+1/-1) round
   the list, 0 included */
uint8_t items_cycle(uint8_t type, uint8_t slot, uint8_t id, int dir);
bool items_read(uint8_t id, uint8_t *buf, uint16_t max);     /* the data, checked; false: missing or damaged */
int  items_add_owner(uint8_t id, uint8_t slot);              /* IP_HAD if kept, else IP_BAD */
int  items_put(uint8_t id, uint8_t type, uint8_t slot, const char *name, const uint8_t *data, uint16_t len);
void items_drop_owner(uint8_t slot);      /* a save erased */
void items_wipe(void);                    /* every item gone */
uint16_t items_top(void);                 /* the SRAM offset where the store's items end, on a 32 KB SRAM (0: smaller, or none) */
uint16_t items_fletcher(const uint8_t *p, uint16_t n);

/* the stats the page's milestones look at, for one save */
void items_stats(const save_t *sv, uint8_t slot, uint16_t out[ITEM_STATS]);

/* ---- the transfer (Options > REWARDS) ---- */
enum { RW_HELLO, RW_SAVES, RW_IMAGE, RW_WAIT, RW_DONE };
/* the save backup: after the saves' stats the console sends the newest copy of the whole save as it is in
   SRAM ('V' size/sum, 'W' pieces) for the page to keep; the page can send one back ('L', 'M', 'N'), which
   waits for the player (title.c: A to look, then YES and the master passcode) and is answered with 'O':
   1 arrived, 0 restored, 2 turned down, 3 arrived damaged / another version */
enum { RO_DONE, RO_ARRIVED, RO_NO, RO_BAD };
typedef struct {
    bool (*send)(void *ctx, const uint8_t *p, uint8_t n);   /* false: busy, try again */
    int  (*recv)(void *ctx, uint8_t *p);                    /* a packet's length, -1 none */
    void *ctx;
    save_t  *sv;
    uint8_t  state, next;
    uint8_t  in_id, in_type, in_slot; uint16_t in_len, in_got; char in_name[ITEM_NAME + 1];
    uint8_t  reply[4], reply_n;
    uint8_t  kept, had;                   /* items this session: new / already there */
    uint16_t img_off, img_sum, img_bank;  /* the backup going out */
    uint16_t rs_len, rs_got, rs_sum;      /* a backup coming in */
    bool     rs_on, restore_ready;        /* receiving one; a good one waits for the player */
    char     msg[41]; uint16_t serial;   /* the latest news for the screen */
} rewards_t;
void rewards_begin(rewards_t *r, save_t *sv, bool (*send)(void *, const uint8_t *, uint8_t),
                   int (*recv)(void *, uint8_t *), void *ctx);
void rewards_poll(rewards_t *r);          /* every frame while linked */
void rewards_restore_answer(rewards_t *r, uint8_t ro);   /* the player's answer to a backup (RO_DONE / RO_NO) */

#endif
