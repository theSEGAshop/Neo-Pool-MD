/* config.h - the adapter's settings, kept in the last 4 KB sector of the Pico 2 W's flash.
 *
 * The browser page (adapter/web/neopool_link.html) writes them: it adds one 256-byte UF2 block for this
 * address to the firmware's UF2, so one drag puts both on the Pico. The layout here and in the page must
 * match (CONFIG_VERSION; the page's tests check it against this file).
 *
 * There is no room or IP address in here: the page pairs players in its lobby and tells each adapter its
 * room through the message server (topic neopoolmd/v1/adapter/<id>/room), so an adapter is set up once. */
#ifndef NPL_CONFIG_H
#define NPL_CONFIG_H

#include <stdint.h>

#define CONFIG_MAGIC   0x414C504Eu       /* "NPLA" */
#define CONFIG_VERSION 2
#define CONFIG_OFFSET  (4u * 1024 * 1024 - 4096)   /* from the start of flash: the last sector of 4 MB */

typedef struct {
    uint32_t magic;
    uint8_t  version, pad[3];
    char     ssid[33];                    /* Wi-Fi name, NUL-terminated */
    char     pass[65];                    /* Wi-Fi password ("" for an open network) */
    char     broker[64];                  /* the message server (MQTT), e.g. broker.emqx.io */
    uint16_t port;                        /* its plain MQTT port (1883; little-endian, as on the Pico) */
    char     id[9];                       /* this adapter's id: 8 hex digits, made by the page */
    char     name[17];                    /* this adapter's / player's name */
    uint32_t sum;                         /* the bytes above added up (a wrong or missing block: no settings) */
} npl_config_t;

#endif
