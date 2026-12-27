/* items.c - the reward items' store and their transfer from neo-pool-md-link (see items.h). */
#include "items.h"
#include <string.h>

static item_t dir[ITEM_MAX];
static int n_items;
static bool ok;
static uint16_t used, end;                 /* store bytes in use (from ITEM_SRAM_BASE); the store's end */
static uint8_t size_code;                  /* the SRAM size found once and kept in the header: 1 16 KB, 2 32 KB */

#define HDR 8

static void rd(uint16_t off, uint8_t *p, uint16_t n) { np_sram_read(off, p, n); }
static void wr(uint16_t off, const uint8_t *p, uint16_t n) { np_sram_write(off, p, n); save_flash = SAVE_FLASH_FRAMES; }
static uint8_t rd1(uint16_t off) { uint8_t v; rd(off, &v, 1); return v; }
static void wr1(uint16_t off, uint8_t v) { wr(off, &v, 1); }

uint16_t items_fletcher(const uint8_t *p, uint16_t n)
{
    uint16_t a = 0, b = 0;
    while (n--) { a = (uint16_t)((a + *p++) % 255); b = (uint16_t)((b + a) % 255); }
    return (uint16_t)(b << 8 | a);
}

/* does writing `top` leave every one of `below` alone? (no: the memory repeats, it is smaller) */
static bool distinct(uint16_t top, const uint16_t *below, int nb)
{
    uint8_t keep[4], t0 = rd1(top);
    for (int i = 0; i < nb; i++) keep[i] = rd1(below[i]);
    const uint8_t probe = (uint8_t)(t0 ^ 0xA5);
    wr1(top, probe);
    bool good = rd1(top) == probe;
    for (int i = 0; i < nb; i++) if (rd1(below[i]) != keep[i]) good = false;
    wr1(top, t0);
    for (int i = 0; i < nb; i++) wr1(below[i], keep[i]);   /* (if it did repeat, put the save's byte back) */
    return good;
}

static void write_header(void)
{
    const uint8_t h[HDR] = { 'N', 'P', 'I', 1, (uint8_t)n_items, size_code, (uint8_t)(used >> 8), (uint8_t)used };
    wr(ITEM_SRAM_BASE, h, HDR);
}

static void hdr_of(const item_t *it, uint8_t *h)
{
    h[0] = it->id; h[1] = it->type; h[2] = (uint8_t)(it->owners >> 8); h[3] = (uint8_t)it->owners;
    h[4] = (uint8_t)(it->len >> 8); h[5] = (uint8_t)it->len; h[6] = (uint8_t)(it->sum >> 8); h[7] = (uint8_t)it->sum;
    for (int i = 0; i < ITEM_NAME; i++) h[8 + i] = (uint8_t)it->name[i];
}

static void scan(void)
{
    uint8_t h[HDR];
    rd(ITEM_SRAM_BASE, h, HDR);
    n_items = 0; used = HDR;
    if (h[0] != 'N' || h[1] != 'P' || h[2] != 'I' || h[3] != 1) { write_header(); return; }
    const int count = h[4];
    const uint16_t claimed = (uint16_t)(h[6] << 8 | h[7]);
    uint16_t off = HDR;
    for (int k = 0; k < count && k < ITEM_MAX; k++) {
        uint8_t ih[ITEM_HDR];
        if ((uint32_t)ITEM_SRAM_BASE + off + ITEM_HDR > end) break;
        rd((uint16_t)(ITEM_SRAM_BASE + off), ih, ITEM_HDR);
        item_t *it = &dir[n_items];
        it->id = ih[0]; it->type = ih[1]; it->owners = (uint16_t)(ih[2] << 8 | ih[3]);
        it->len = (uint16_t)(ih[4] << 8 | ih[5]); it->sum = (uint16_t)(ih[6] << 8 | ih[7]);
        for (int i = 0; i < ITEM_NAME; i++) { char c = (char)ih[8 + i]; it->name[i] = (c >= ' ' && c <= 'z') ? c : ' '; }
        it->name[ITEM_NAME] = 0;
        if (!it->id || it->type < IT_TABLE || it->type > IT_CARPET || it->len > ITEM_DATA_MAX ||
            (uint32_t)ITEM_SRAM_BASE + off + ITEM_HDR + it->len > end) break;   /* damaged from here: dropped */
        it->off = (uint16_t)(off + ITEM_HDR);
        off = (uint16_t)(off + ITEM_HDR + it->len);
        n_items++;
    }
    used = off;
    if (n_items != count || used != claimed || h[5] != size_code) write_header();
}

bool items_open(void)
{
    static const uint16_t low3[3] = { 0x3FF0, 0x1FF0, 0x0FF0 }, low2[2] = { 0x1FF0, 0x0FF0 };
    ok = false; n_items = 0;
    /* the size was found before and kept in the store's header: no test writes at power-on. (On an 8 KB
       SRAM 0x2000 repeats bank 0, which starts with the save's own magic, never this header.) */
    uint8_t h[HDR];
    rd(ITEM_SRAM_BASE, h, HDR);
    if (h[0] == 'N' && h[1] == 'P' && h[2] == 'I' && h[3] == 1 && (h[5] == 1 || h[5] == 2)) {
        size_code = h[5]; end = size_code == 2 ? 0x8000 : 0x4000;
        ok = true; scan();
        return true;
    }
    if (distinct(0x7FF0, low3, 3)) { end = 0x8000; size_code = 2; }   /* 32 KB: 24 KB of items */
    else if (distinct(0x3FF0, low2, 2)) { end = 0x4000; size_code = 1; }   /* 16 KB: 8 KB */
    else return false;                                     /* 8 KB: the saves fill it */
    ok = true;
    scan();
    return true;
}

bool items_ok(void) { return ok; }
uint16_t items_top(void) { return ok && size_code == 2 ? (uint16_t)(ITEM_SRAM_BASE + used) : 0; }
uint16_t items_free(void) { if (!ok) return 0; const uint32_t f = (uint32_t)(end - ITEM_SRAM_BASE) - used; return f > ITEM_HDR ? (uint16_t)(f - ITEM_HDR) : 0; }
int items_count(void) { return n_items; }
const item_t *items_at(int k) { return k >= 0 && k < n_items ? &dir[k] : 0; }
const item_t *items_get(uint8_t id) { for (int k = 0; k < n_items; k++) if (dir[k].id == id) return &dir[k]; return 0; }
bool items_owned(uint8_t id, uint8_t slot) { const item_t *it = items_get(id); return it && slot < 16 && (it->owners >> slot) & 1; }

void items_owned_mask(uint8_t slot, uint32_t *lo, uint32_t *hi)
{
    *lo = *hi = 0;
    for (int k = 0; k < n_items; k++)
        if (slot < 16 && ((dir[k].owners >> slot) & 1) && dir[k].id < 64) {
            if (dir[k].id < 32) *lo |= 1ul << dir[k].id; else *hi |= 1ul << (dir[k].id - 32);
        }
}

static bool same_look(uint8_t want, uint8_t type) { return want == IT_TABLE ? (type == IT_TABLE || type == IT_SKIN) : want == type; }

uint8_t items_cycle(uint8_t type, uint8_t slot, uint8_t id, int dir_)
{
    uint8_t ids[ITEM_MAX + 1]; int n = 0, at = 0;
    ids[n++] = 0;
    for (int k = 0; k < n_items; k++) if (same_look(type, dir[k].type) && slot < 16 && ((dir[k].owners >> slot) & 1)) ids[n++] = dir[k].id;
    for (int k = 0; k < n; k++) if (ids[k] == id) at = k;
    return ids[(at + n + (dir_ < 0 ? -1 : 1)) % n];
}

bool items_read(uint8_t id, uint8_t *buf, uint16_t max)
{
    const item_t *it = items_get(id);
    if (!it || it->len > max) return false;
    rd((uint16_t)(ITEM_SRAM_BASE + it->off), buf, it->len);
    return items_fletcher(buf, it->len) == it->sum;
}

static void write_item_hdr(const item_t *it)
{
    uint8_t h[ITEM_HDR];
    hdr_of(it, h);
    wr((uint16_t)(ITEM_SRAM_BASE + it->off - ITEM_HDR), h, ITEM_HDR);
}

int items_add_owner(uint8_t id, uint8_t slot)
{
    for (int k = 0; k < n_items; k++)
        if (dir[k].id == id) { dir[k].owners |= (uint16_t)(1u << slot); write_item_hdr(&dir[k]); return IP_HAD; }
    return IP_BAD;
}

int items_put(uint8_t id, uint8_t type, uint8_t slot, const char *name, const uint8_t *data, uint16_t len)
{
    if (!ok || !id || slot >= 16 || type < IT_TABLE || type > IT_CARPET || len > ITEM_DATA_MAX) return IP_BAD;
    if (items_get(id)) return items_add_owner(id, slot);
    if (n_items >= ITEM_MAX || (uint32_t)used + ITEM_HDR + len > (uint32_t)(end - ITEM_SRAM_BASE)) return IP_FULL;
    item_t *it = &dir[n_items];
    it->id = id; it->type = type; it->owners = (uint16_t)(1u << slot); it->len = len;
    it->sum = items_fletcher(data, len);
    int i = 0;
    for (; i < ITEM_NAME && name[i]; i++) it->name[i] = name[i];
    for (; i < ITEM_NAME; i++) it->name[i] = ' ';
    it->name[ITEM_NAME] = 0;
    it->off = (uint16_t)(used + ITEM_HDR);
    wr((uint16_t)(ITEM_SRAM_BASE + it->off), data, len);        /* the data first, the header last */
    write_item_hdr(it);
    n_items++;
    used = (uint16_t)(used + ITEM_HDR + len);
    write_header();
    return IP_STORED;
}

/* moves bytes down inside the store (an item removed) */
static void slide(uint16_t to, uint16_t from, uint16_t n)
{
    uint8_t b[64];
    while (n) {
        const uint16_t k = n > sizeof b ? (uint16_t)sizeof b : n;
        rd((uint16_t)(ITEM_SRAM_BASE + from), b, k);
        wr((uint16_t)(ITEM_SRAM_BASE + to), b, k);
        to = (uint16_t)(to + k); from = (uint16_t)(from + k); n = (uint16_t)(n - k);
    }
}

void items_drop_owner(uint8_t slot)
{
    if (!ok || slot >= 16) return;
    bool changed = false;
    for (int k = 0; k < n_items; ) {
        item_t *it = &dir[k];
        if (!((it->owners >> slot) & 1)) { k++; continue; }
        it->owners &= (uint16_t)~(1u << slot);
        changed = true;
        if (it->owners) { write_item_hdr(it); k++; continue; }
        /* nobody owns it now: the items after it move down over it */
        const uint16_t start = (uint16_t)(it->off - ITEM_HDR), size = (uint16_t)(ITEM_HDR + it->len);
        slide(start, (uint16_t)(start + size), (uint16_t)(used - start - size));
        used = (uint16_t)(used - size);
        for (int j = k; j + 1 < n_items; j++) { dir[j] = dir[j + 1]; dir[j].off = (uint16_t)(dir[j].off - size); }
        n_items--;
        write_header();
    }
    (void)changed;
}

void items_wipe(void)
{
    if (!ok) return;
    n_items = 0; used = HDR;
    write_header();
}

void items_stats(const save_t *sv, uint8_t slot, uint16_t o[ITEM_STATS])
{
    const profile_t *p = &sv->prof[slot];
    uint32_t played = 0, won = 0;
    uint16_t modes = 0, cpu = 0;
    for (int m = 0; m < GM_COUNT; m++) {
        played += p->mode[m].played; won += p->mode[m].won;
        if (p->mode[m].played) modes |= (uint16_t)(1u << m);
    }
    for (int l = 0; l < CPU_LEVELS; l++) if (p->cpu_won[l]) cpu |= (uint16_t)(1u << l);
    const uint32_t hours = p->time_s / 3600;
    o[0] = (uint16_t)(played > 65535 ? 65535 : played); o[1] = (uint16_t)(won > 65535 ? 65535 : won);
    o[2] = p->best_streak; o[3] = p->best_run; o[4] = p->break_runs; o[5] = p->break_dishes;
    o[6] = cpu; o[7] = modes; o[8] = p->link_played; o[9] = p->link_won; o[10] = p->safeties;
    o[11] = p->longest_pot; o[12] = (uint16_t)(hours > 65535 ? 65535 : hours);
}

/* ------------------------------------------------------------------ the transfer */

static uint8_t rx_buf[ITEM_DATA_MAX];

#define say(...) do { mini_fmt(r->msg, sizeof r->msg, __VA_ARGS__); r->serial++; } while (0)
#include "minifmt.h"
#define mini_fmt mini_snprintf

void rewards_begin(rewards_t *r, save_t *sv, bool (*send)(void *, const uint8_t *, uint8_t), int (*recv)(void *, uint8_t *), void *ctx)
{
    memset(r, 0, sizeof *r);
    r->sv = sv; r->send = send; r->recv = recv; r->ctx = ctx;
    r->state = RW_HELLO;
    say("CONNECTED - SENDING YOUR SAVES");
}

static bool profile_packet(const rewards_t *r, uint8_t slot, uint8_t *p)
{
    const profile_t *pr = &r->sv->prof[slot];
    if (!pr->used) return false;
    uint16_t st[ITEM_STATS];
    uint32_t lo, hi;
    items_stats(r->sv, slot, st);
    items_owned_mask(slot, &lo, &hi);
    int n = 0;
    p[n++] = 'P'; p[n++] = slot; p[n++] = (uint8_t)(pr->kind | (r->sv->master == slot ? 0x80 : 0));
    for (int i = 0; i < 8; i++) p[n++] = (uint8_t)(i < NAME_LEN ? pr->name[i] : ' ');
    for (int i = 0; i < ITEM_STATS; i++) { p[n++] = (uint8_t)(st[i] >> 8); p[n++] = (uint8_t)st[i]; }
    for (int i = 0; i < 4; i++) p[n++] = (uint8_t)(lo >> (8 * i));
    for (int i = 0; i < 4; i++) p[n++] = (uint8_t)(hi >> (8 * i));
    return true;                                  /* n == 45 */
}

static void name_of(const rewards_t *r, uint8_t slot, char *out)
{
    int n = 0;
    if (slot < NUM_PROFILES) for (; n < NAME_LEN && n < 8; n++) out[n] = r->sv->prof[slot].name[n];
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}

#define IMG_PIECE 40

void rewards_restore_answer(rewards_t *r, uint8_t ro)
{
    r->restore_ready = false;
    r->reply[0] = 'O'; r->reply[1] = ro; r->reply_n = 2;
    say(ro == RO_DONE ? "BACKUP RESTORED" : "NOT USED - YOUR SAVES ARE KEPT");
}

static void got(rewards_t *r, const uint8_t *p, int n)
{
    switch (p[0]) {
    case 'L': {                                    /* a backup coming back */
        if (n < 6 || p[1] != 1 || r->state < RW_WAIT) return;
        r->rs_len = (uint16_t)(p[2] << 8 | p[3]); r->rs_sum = (uint16_t)(p[4] << 8 | p[5]); r->rs_got = 0;
        r->restore_ready = false;
        r->rs_on = r->rs_len == sizeof(save_t);
        if (r->rs_on) { save_restore_buffer(); say("A BACKUP IS ARRIVING..."); }
        else { r->reply[0] = 'O'; r->reply[1] = RO_BAD; r->reply_n = 2; say("BACKUP FROM ANOTHER VERSION"); }
        break; }
    case 'M': {
        if (!r->rs_on || n < 4) return;
        const uint16_t off = (uint16_t)(p[1] << 8 | p[2]), k = (uint16_t)(n - 3);
        if (off != r->rs_got || off + k > r->rs_len) { r->rs_on = false; return; }
        memcpy(save_restore_buffer() + off, p + 3, k);
        r->rs_got = (uint16_t)(r->rs_got + k);
        break; }
    case 'N': {
        if (!r->rs_on) return;
        r->rs_on = false;
        const bool good = r->rs_got == r->rs_len && items_fletcher(save_restore_buffer(), r->rs_len) == r->rs_sum &&
                          save_restore_check();
        r->restore_ready = good;
        r->reply[0] = 'O'; r->reply[1] = good ? RO_ARRIVED : RO_BAD; r->reply_n = 2;
        say(good ? "A BACKUP ARRIVED: PRESS A" : "THE BACKUP ARRIVED DAMAGED");
        break; }
    case 'I': {
        if (n < 6) return;
        r->in_id = p[1]; r->in_type = p[2]; r->in_slot = p[3];
        r->in_len = (uint16_t)(p[4] << 8 | p[5]); r->in_got = 0;
        int k = 0;
        for (; k < ITEM_NAME && 6 + k < n; k++) r->in_name[k] = (char)p[6 + k];
        r->in_name[k] = 0;
        uint8_t ans;
        if (!items_ok() || r->in_slot >= NUM_PROFILES || !r->sv->prof[r->in_slot].used ||
            r->in_type < IT_TABLE || r->in_type > IT_CARPET || r->in_len > ITEM_DATA_MAX || !r->in_id) ans = 3;
        else if (items_get(r->in_id)) { items_add_owner(r->in_id, r->in_slot); ans = 1; r->had++; }
        else if (r->in_len + ITEM_HDR > items_free() + ITEM_HDR || items_count() >= ITEM_MAX) ans = 2;
        else ans = 0;
        char nm[NAME_LEN + 1]; name_of(r, r->in_slot, nm);
        if (ans == 0) say("RECEIVING %s FOR %s", r->in_name, nm);
        else if (ans == 1) say("%s: %s (KEPT ALREADY)", nm, r->in_name);
        else if (ans == 2) say("NO ROOM FOR %s", r->in_name);
        r->reply[0] = 'R'; r->reply[1] = r->in_id; r->reply[2] = ans; r->reply_n = 3;
        if (ans) r->in_id = 0;
        break; }
    case 'C': {
        if (n < 4 || p[1] != r->in_id || !r->in_id) return;
        const uint16_t off = (uint16_t)(p[2] << 8 | p[3]), k = (uint16_t)(n - 4);
        if (off != r->in_got || off + k > r->in_len) return;     /* (the link keeps order: never) */
        memcpy(rx_buf + off, p + 4, k);
        r->in_got = (uint16_t)(r->in_got + k);
        break; }
    case 'E': {
        if (n < 4 || p[1] != r->in_id || !r->in_id) return;
        const uint16_t sum = (uint16_t)(p[2] << 8 | p[3]);
        uint8_t k;
        if (r->in_got != r->in_len || items_fletcher(rx_buf, r->in_len) != sum) k = 1;
        else {
            const int s = items_put(r->in_id, r->in_type, r->in_slot, r->in_name, rx_buf, r->in_len);
            k = s == IP_STORED || s == IP_HAD ? 0 : 2;
        }
        char nm[NAME_LEN + 1]; name_of(r, r->in_slot, nm);
        if (k == 0) { r->kept++; say("%s GOT %s!", nm, r->in_name); }
        else say(k == 1 ? "%s ARRIVED DAMAGED" : "NO ROOM FOR %s", r->in_name);
        r->reply[0] = 'K'; r->reply[1] = r->in_id; r->reply[2] = k; r->reply_n = 3;
        r->in_id = 0;
        break; }
    case 'Q':
        r->state = RW_DONE;
        if (r->kept) say("ALL DONE - %d NEW ITEM%s", r->kept, r->kept == 1 ? "" : "S");
        else say("ALL DONE - NOTHING NEW THIS TIME");
        break;
    default: break;
    }
}

void rewards_poll(rewards_t *r)
{
    uint8_t p[48];
    if (r->reply_n) {                                  /* an answer goes first */
        if (r->send(r->ctx, r->reply, r->reply_n)) r->reply_n = 0;
        return;
    }
    switch (r->state) {
    case RW_HELLO: {
        const uint16_t f = items_free();
        int saves = 0;
        for (int s = 0; s < NUM_PROFILES; s++) saves += r->sv->prof[s].used != 0;
        const uint8_t h[7] = { 'H', 1, ITEM_ART_VERSION, (uint8_t)saves, (uint8_t)(f >> 8), (uint8_t)f, (uint8_t)items_ok() };
        if (r->send(r->ctx, h, 7)) { r->state = RW_SAVES; r->next = 0; }
        return; }
    case RW_SAVES:
        while (r->next < NUM_PROFILES && !r->sv->prof[r->next].used) r->next++;
        if (r->next >= NUM_PROFILES) {
            r->state = RW_IMAGE; r->img_off = 0xFFFF;
            const int b = save_newest_bank();
            if (b < 0 || save_locked()) { r->img_off = sizeof(save_t); return; }   /* nothing saved yet: no backup */
            r->img_bank = (uint16_t)(b * SAVE_BANK_SIZE);
            uint16_t a = 0, c = 0;                 /* items_fletcher over the copy in SRAM, a piece at a time */
            for (uint16_t off = 0; off < sizeof(save_t); off += IMG_PIECE) {
                const uint16_t k = sizeof(save_t) - off < IMG_PIECE ? (uint16_t)(sizeof(save_t) - off) : IMG_PIECE;
                np_sram_read((uint16_t)(r->img_bank + off), p, k);
                for (uint16_t i = 0; i < k; i++) { a = (uint16_t)((a + p[i]) % 255); c = (uint16_t)((c + a) % 255); }
            }
            r->img_sum = (uint16_t)(c << 8 | a);
            return;
        }
        if (profile_packet(r, r->next, p) && r->send(r->ctx, p, 45)) r->next++;
        return;
    case RW_IMAGE:
        if (r->img_off == 0xFFFF) {                /* the backup's size and check */
            const uint8_t h[6] = { 'V', 1, (uint8_t)(sizeof(save_t) >> 8), (uint8_t)sizeof(save_t), (uint8_t)(r->img_sum >> 8), (uint8_t)r->img_sum };
            if (r->send(r->ctx, h, 6)) { r->img_off = 0; say("BACKING UP YOUR SAVES..."); }
            return;
        }
        if (r->img_off >= sizeof(save_t)) {
            const uint8_t z = 'Z';
            if (r->send(r->ctx, &z, 1)) { r->state = RW_WAIT; say("WAITING FOR YOUR REWARDS..."); }
            return;
        } else {
            const uint16_t k = sizeof(save_t) - r->img_off < IMG_PIECE ? (uint16_t)(sizeof(save_t) - r->img_off) : IMG_PIECE;
            p[0] = 'W'; p[1] = (uint8_t)(r->img_off >> 8); p[2] = (uint8_t)r->img_off;
            np_sram_read((uint16_t)(r->img_bank + r->img_off), p + 3, k);
            if (r->send(r->ctx, p, (uint8_t)(3 + k))) r->img_off = (uint16_t)(r->img_off + k);
        }
        return;
    default: break;
    }
    const int n = r->recv(r->ctx, p);
    if (n > 0) got(r, p, n);
}
