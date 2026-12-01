/* main.c - the Neo-Pool link adapter on a Raspberry Pi Pico 2 W (pico-sdk 2.x, PICO_BOARD=pico2_w).
 *
 *   core 1: the console's port 2 - bridge.c (the game's own link protocol, the other console's part) and
 *           chan.c (numbered, acknowledged packets to the other adapter), serviced without a pause
 *   core 0: Wi-Fi (CYW43, lwIP polled) and the public message server (MQTT, lwIP's client)
 * Between them two one-way rings of frames, each with one writer and one reader (no locks).
 *
 * The message server (topics under neopoolmd/v1/):
 *   adapter/<id>/status   "1" while we are connected (retained; our last will sets "0")
 *   adapter/<id>/room     the room the browser page has paired us into (retained, set by the page; "" none)
 *   room/<room>/<id>      what we send the other adapter; we listen to room/<room>/+ and skip our own
 *
 * Wiring (adapter/README.md): GP2-GP5 = console pins 1-4 (D0-D3), GP6 = console pin 9 (TR: the console's
 * strobe, read), GP7 = console pin 7 (TH: our strobe), GND = pin 8, all through a bidirectional level
 * shifter. Every line is open drain here: an input, or driven low; never driven high.
 *
 * LED: off = no Wi-Fi; slow blink = reaching the message server; a blink every 2 s = ready, not paired
 * (pair in the browser page); a blink a second = paired, waiting for the other adapter; double blink =
 * both adapters there, waiting for the consoles; on = linked. Fast flicker: no settings. */
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/cyw43_arch.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "lwip/apps/mqtt.h"
#include "config.h"
#include "../bridge.h"
#include "../chan.h"

#define PIN_D0     2                     /* GP2-GP5: D0-D3 */
#define PIN_PEER   6                     /* the console's strobe (its TR, pin 9) */
#define PIN_OURS   7                     /* our strobe, to the console's TH (pin 7) */
#define PIN_LED    8                     /* optional external LED (pin 11, through a resistor to GND): copies the built-in one */
#define PREFIX     "neopoolmd/v1/"

/* ---------------- the rings between the cores ---------------- */
#define RING 64
#define FMAX (1 + CH_ID + 8 + LINK_MAX + 8)
typedef struct { uint8_t f[RING][FMAX]; uint8_t n[RING]; volatile uint32_t w, r; } ring_t;
static ring_t to_net, to_link;          /* core 1 -> core 0 (publish to the room), core 0 -> core 1 */

static bool ring_put(ring_t *q, const uint8_t *f, uint16_t n)
{
    if (n > FMAX || q->w - q->r >= RING) return false;
    const uint32_t i = q->w % RING;
    memcpy(q->f[i], f, n); q->n[i] = (uint8_t)n;
    __dmb();
    q->w++;
    return true;
}
static int ring_get(ring_t *q, uint8_t *f)
{
    if (q->w == q->r) return -1;
    __dmb();                                           /* see the frame's bytes only after seeing w move */
    const uint32_t i = q->r % RING;
    const int n = q->n[i];
    memcpy(f, q->f[i], n);
    __dmb();
    q->r++;
    return n;
}

/* ---------------- core 1: the console and the channel ---------------- */
static bridge_t br;
static chan_t ch;
static volatile uint8_t led_state;      /* bridge_status, for core 0's LED */

static uint8_t hw_read(void *ctx)
{
    (void)ctx;
    const uint32_t v = gpio_get_all();
    return (uint8_t)(((v >> PIN_D0) & 0x0F) | (((v >> PIN_PEER) & 1) << 4));
}

static void hw_set(void *ctx, uint8_t low)
{
    (void)ctx;
    /* a line driven low = an output (its output value is always 0); let go = an input */
    uint32_t out = (uint32_t)(low & 0x0F) << PIN_D0;
    if (low & 0x10) out |= 1u << PIN_OURS;
    const uint32_t all = (0x0Fu << PIN_D0) | (1u << PIN_OURS);
    gpio_set_dir_masked(all, out);
}

static bool bridge_out(void *ctx, const uint8_t *f, uint16_t n) { (void)ctx; return chan_from_bridge(&ch, f, n); }
static bool chan_out(void *ctx, const uint8_t *m, uint16_t n) { (void)ctx; return ring_put(&to_net, m, n); }

static void core1_main(void)
{
    bridge_init(&br, hw_read, hw_set, 0, bridge_out, 0);
    chan_init(&ch, &br, chan_out, 0);
    uint64_t next = time_us_64();
    uint8_t f[FMAX];
    for (;;) {
        const uint32_t now = (uint32_t)(time_us_64() / 1000);
        int n;
        while ((n = ring_get(&to_link, f)) >= 0) {
            if (f[0] == 'U' && n >= 3) chan_up(&ch, true, (uint16_t)(f[1] << 8 | f[2]), now);   /* in a room */
            else if (f[0] == 'X') { if (ch.up) chan_up(&ch, false, 0, now); }                   /* out of it */
            else if (f[0] == 'M' && n > 1 + CH_ID) {                                             /* from the room */
                char id[CH_ID + 1];
                memcpy(id, &f[1], CH_ID); id[CH_ID] = 0;
                chan_in(&ch, id, &f[1 + CH_ID], (uint16_t)(n - 1 - CH_ID));
            }
        }
        bridge_service(&br, 64);
        chan_tick(&ch, now);
        if (time_us_64() >= next) {                    /* 60 Hz, like the console's frames */
            next += 16667;
            bridge_frame(&br);
            led_state = bridge_status(&br);
        }
    }
}

/* ---------------- core 0: Wi-Fi and the message server ---------------- */
static const npl_config_t *cfg = (const npl_config_t *)(XIP_BASE + CONFIG_OFFSET);

static bool config_ok(void)
{
    if (cfg->magic != CONFIG_MAGIC || cfg->version != CONFIG_VERSION) return false;
    const uint8_t *p = (const uint8_t *)cfg;
    uint32_t s = 0;
    for (size_t i = 0; i < offsetof(npl_config_t, sum); i++) s += p[i];
    return s == cfg->sum && cfg->ssid[0] && cfg->broker[0] && strlen(cfg->id) == CH_ID;
}

static mqtt_client_t *mq;
static enum { MQ_IDLE, MQ_RESOLVING, MQ_CONNECTING, MQ_UP } mq_st;
static int dbg_err = 0;
static ip_addr_t broker_ip;
static uint64_t retry_at_us;
static uint64_t mq_started_us;
static char client_id[24], t_status[64], t_ctl[64];
static char room[17], t_pub[64], t_sub[64];
static bool room_live;                  /* subscribed to the room and told core 1 */
static bool room_sub_pending;           /* SUBSCRIBE sent, SUBACK not yet back */
static char in_topic[96]; static uint8_t in_buf[FMAX]; static uint16_t in_n; static bool in_skip;

static void post(const uint8_t *f, uint16_t n) { while (!ring_put(&to_link, f, n)) tight_loop_contents(); }

static void room_left(void)
{
    if (room_live) { const uint8_t x = 'X'; post(&x, 1); room_live = false; }
}

static void on_room_sub(void *arg, err_t err)
{
    (void)arg;
    room_sub_pending = false;
    if (err != ERR_OK || !room[0] || room_live) return;
    const uint16_t ep = (uint16_t)(time_us_32() ^ (time_us_32() >> 16));
    const uint8_t u[3] = { 'U', (uint8_t)(ep >> 8), (uint8_t)ep };
    post(u, 3);                                        /* core 1: in the room, a new epoch */
    room_live = true;
}

static bool room_ok(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }

static void set_room(const uint8_t *p, uint16_t n)    /* the page has (un)paired us */
{
    char r[17]; uint16_t k = 0;
    for (uint16_t i = 0; i < n && k < 16; i++) if (room_ok((char)p[i])) r[k++] = (char)p[i];
    r[k] = 0;
    if (!strcmp(r, room) && (room_live || room_sub_pending || !room[0])) return;
    if (room[0] && mq && mq_st == MQ_UP) mqtt_unsubscribe(mq, t_sub, NULL, NULL);
    room_left();
    strcpy(room, r);
    if (!room[0]) return;
    snprintf(t_pub, sizeof t_pub, PREFIX "room/%s/%s", room, cfg->id);
    snprintf(t_sub, sizeof t_sub, PREFIX "room/%s/+", room);
    if (mq && mq_st == MQ_UP && mqtt_subscribe(mq, t_sub, 0, on_room_sub, NULL) == ERR_OK) room_sub_pending = true;
}

static void on_pub_start(void *arg, const char *topic, u32_t tot_len)
{
    (void)arg;
    strncpy(in_topic, topic, sizeof in_topic - 1); in_topic[sizeof in_topic - 1] = 0;
    in_n = 0;
    in_skip = tot_len > sizeof in_buf - 1 - CH_ID;     /* not one of ours */
}

static void on_pub_data(void *arg, const u8_t *data, u16_t len, u8_t flags)
{
    (void)arg;
    if (!in_skip) {
        if (in_n + len > sizeof in_buf - 1 - CH_ID) in_skip = true;
        else { memcpy(&in_buf[1 + CH_ID + in_n], data, len); in_n = (uint16_t)(in_n + len); }
    }
    if (!(flags & MQTT_DATA_FLAG_LAST) || in_skip) return;
    if (!strcmp(in_topic, t_ctl)) { set_room(&in_buf[1 + CH_ID], in_n); return; }
    if (room[0] && !strncmp(in_topic, t_sub, strlen(t_sub) - 1)) {   /* room/<room>/<sender> */
        const char *sender = in_topic + strlen(t_sub) - 1;
        if (strlen(sender) != CH_ID || !strcmp(sender, cfg->id) || !room_live) return;   /* ours, or not in yet */
        in_buf[0] = 'M';
        memcpy(&in_buf[1], sender, CH_ID);
        post(in_buf, (uint16_t)(1 + CH_ID + in_n));
    }
}

static void mq_drop(void)
{
    if (!dbg_err) dbg_err = 4;
    printf("MQTT DROP (was state %d)\n", mq_st);
    room_left();
    mq_st = MQ_IDLE;                                   /* first: mqtt_disconnect() calls on_connect() again */
    if (mq) mqtt_disconnect(mq);
    retry_at_us = time_us_64() + 3000000;              /* try again in 3 s */
}

static void on_connect(mqtt_client_t *client, void *arg, mqtt_connection_status_t status)
{
    (void)arg;
    printf("MQTT CONNECT STATUS: %d\n", status);
    if (status != MQTT_CONNECT_ACCEPTED) {
        if (mq_st == MQ_IDLE) return;                  /* our own mq_drop() closing it */
        dbg_err = (status >= MQTT_CONNECT_REFUSED_PROTOCOL_VERSION && status <= MQTT_CONNECT_REFUSED_NOT_AUTHORIZED_) ? 3 : 4;
        mq_drop(); return;
    }
    dbg_err = 0;
    mq_st = MQ_UP;
    mqtt_set_inpub_callback(client, on_pub_start, on_pub_data, NULL);
    mqtt_subscribe(client, t_ctl, 0, NULL, NULL);      /* the room the page gives us (retained) */
    mqtt_publish(client, t_status, "1", 1, 0, 1, NULL, NULL);
    room_sub_pending = false;
    if (room[0] && mqtt_subscribe(client, t_sub, 0, on_room_sub, NULL) == ERR_OK) room_sub_pending = true;   /* back in after a drop */
}

static void connect_now(void)
{
    if (!mq) mq = mqtt_client_new();
    if (!mq) { dbg_err = 2; mq_drop(); return; }
    struct mqtt_connect_client_info_t ci;
    memset(&ci, 0, sizeof ci);
    ci.client_id = client_id;
    ci.keep_alive = 30;
    ci.will_topic = t_status; ci.will_msg = "0"; ci.will_qos = 0; ci.will_retain = 1;
    mq_st = MQ_CONNECTING;
    if (mqtt_client_connect(mq, &broker_ip, cfg->port ? cfg->port : 1883, on_connect, NULL, &ci) != ERR_OK) { dbg_err = 2; mq_drop(); }
}

static void on_dns(const char *name, const ip_addr_t *ip, void *arg)
{
    (void)name; (void)arg;
    if (mq_st != MQ_RESOLVING) return;
    if (!ip) { dbg_err = 1; printf("DNS FAIL: %s\n", name); mq_drop(); return; }
    printf("DNS OK: %s -> %s\n", name, ipaddr_ntoa(ip));
    broker_ip = *ip;
    connect_now();
}
static void mq_start(void)
{
    mq_started_us = time_us_64();
    if (ipaddr_aton(cfg->broker, &broker_ip)) { connect_now(); return; }
    mq_st = MQ_RESOLVING;
    const err_t e = dns_gethostbyname(cfg->broker, &broker_ip, on_dns, NULL);
    if (e == ERR_OK) connect_now();
    else if (e != ERR_INPROGRESS) mq_drop();
}

static void led(bool on)
{
    static int last = -1;                              /* the CYW43 LED is an SPI command: only send changes */
    if (last == (int)on) return;
    last = on;
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on); gpio_put(PIN_LED, on);
}

static void led_frame(bool wifi)
{
    const uint32_t ms = to_ms_since_boot(get_absolute_time());
    bool on;
    if (!wifi) on = false;
    else if (mq_st != MQ_UP) on = dbg_err ? (((ms % 2000) / 250 < (uint32_t)dbg_err) && (((ms % 2000) % 250) < 120)) : ((ms / 500) & 1);
    else if (!room[0]) on = (ms % 2000) < 80;                          /* ready: pair in the page */
    else switch (led_state) {
        case 3:  on = true; break;                                     /* linked */
        case 2:  { const uint32_t t = ms % 1000; on = t < 80 || (t >= 200 && t < 280); break; }   /* double */
        default: on = (ms % 1000) < 80; break;                         /* waiting for the other adapter */
    }
    led(on);
}

int main(void)
{
    stdio_init_all();
    sleep_ms(1500);   /* gives Windows 1.5s to enumerate USB Serial (COMx) before Wi-Fi starts */
    /* the console lines first: inputs, output value 0, no pulls (the level shifter pulls them up) */
    const uint32_t all = (0x0Fu << PIN_D0) | (1u << PIN_PEER) | (1u << PIN_OURS);
    gpio_init_mask(all);
    gpio_set_dir_in_masked(all);
    gpio_put_masked(all, 0);
    for (int p = PIN_D0; p <= PIN_OURS; p++) gpio_disable_pulls(p);
    gpio_init(PIN_LED);                                /* the external LED: an output, off (fine with nothing fitted) */
    gpio_set_dir(PIN_LED, GPIO_OUT);
    gpio_put(PIN_LED, 0);
    multicore_launch_core1(core1_main);                /* the console is looked after from now on */

    /* the Wi-Fi country comes from the settings ("" / unknown: worldwide); read it before init, which needs it */
    const bool have_cfg = config_ok();
    const uint32_t country = npl_country_value(have_cfg ? cfg->country : "");
    printf("Wi-Fi country %c%c\n", (char)(country & 0xFF), (char)(country >> 8));
    if (cyw43_arch_init_with_country(country)) { printf("CYW43 INIT FAILED\n"); for (;;) tight_loop_contents(); }
    if (!have_cfg) {                                /* no settings: fast flicker, the console side still idles */
        printf("NO SETTINGS at flash+0x%x (magic %08lx): make the .uf2 with the browser page\n", CONFIG_OFFSET, (unsigned long)cfg->magic);
        for (;;) { led((to_ms_since_boot(get_absolute_time()) / 60) & 1); sleep_ms(10); }
    }
    snprintf(client_id, sizeof client_id, "npl-%s-%04x", cfg->id, (unsigned)(time_us_32() & 0xFFFF));
    snprintf(t_status, sizeof t_status, PREFIX "adapter/%s/status", cfg->id);
    snprintf(t_ctl, sizeof t_ctl, PREFIX "adapter/%s/room", cfg->id);
    cyw43_arch_enable_sta_mode();
    bool wifi = false;
    uint8_t f[FMAX];
    static uint8_t pend[FMAX]; static int pend_n = -1;
    for (;;) {
        if (!wifi) {
            led(false);
            cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);     /* start clean after a drop */
            printf("WIFI: joining \"%s\"...\n", cfg->ssid);
            const bool open = cfg->pass[0] == 0;           /* pass is an array: test its first char, not the pointer */
            const int rc = cyw43_arch_wifi_connect_timeout_ms(cfg->ssid, open ? NULL : cfg->pass,
                                                              open ? CYW43_AUTH_OPEN : CYW43_AUTH_WPA2_MIXED_PSK, 20000);
            wifi = rc == 0;
            if (!wifi) {
                printf("WIFI FAIL: rc=%d link=%d\n", rc, cyw43_wifi_link_status(&cyw43_state, CYW43_ITF_STA));
                sleep_ms(2000); continue;
            }
            /* Wi-Fi power saving off (set after every join): steadier ping, less jitter between the consoles.
               The same setting as MicroPython's wlan.config(pm=0xa11140). */
            cyw43_wifi_pm(&cyw43_state, cyw43_pm_value(CYW43_NO_POWERSAVE_MODE, 200, 1, 1, 10));
            printf("WIFI UP! IP: %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
            retry_at_us = 0;
        }
        cyw43_arch_poll();
        const uint64_t now = time_us_64();
        if (cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) != CYW43_LINK_UP) {   /* Wi-Fi lost */
            mq_drop(); wifi = false; continue;
        }
        if (mq_st == MQ_UP && mq && !mqtt_client_is_connected(mq)) mq_drop();   /* the server went away */
        if ((mq_st == MQ_RESOLVING || mq_st == MQ_CONNECTING) && now - mq_started_us > 10000000) mq_drop();
        if (mq_st == MQ_IDLE && now >= retry_at_us && netif_default && !ip4_addr_isany_val(*netif_ip4_addr(netif_default))) mq_start();
        if (mq_st == MQ_UP && room_live) {
            /* core 1's messages to the room, while the client has room for them */
            for (int k = 0; k < 8; k++) {
                if (pend_n < 0) pend_n = ring_get(&to_net, pend);
                if (pend_n < 0 || mqtt_publish(mq, t_pub, pend, (u16_t)pend_n, 0, 0, NULL, NULL) != ERR_OK) break;
                pend_n = -1;
            }
        } else {
            pend_n = -1;
            while (ring_get(&to_net, f) >= 0) {}       /* nowhere to send them */
        }
        led_frame(wifi);
        sleep_ms(1);
    }
}
