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
    uint8_t  version;
    char     country[3];                  /* Wi-Fi country, 2 capital letters + NUL ("GB"); "" or unknown = worldwide.
                                             These were the 3 pad bytes (always 0) of the first version-2 blocks, so
                                             older settings still parse: they just mean "worldwide". */
    char     ssid[33];                    /* Wi-Fi name, NUL-terminated */
    char     pass[65];                    /* Wi-Fi password ("" for an open network) */
    char     broker[64];                  /* the message server (MQTT), e.g. broker.emqx.io */
    uint16_t port;                        /* its plain MQTT port (1883; little-endian, as on the Pico) */
    char     id[9];                       /* this adapter's id: 8 hex digits, made by the page */
    char     name[17];                    /* this adapter's / player's name */
    uint32_t sum;                         /* the bytes above added up (a wrong or missing block: no settings) */
} npl_config_t;

/* The countries the CYW43 driver knows (pico-sdk lib/cyw43-driver/src/cyw43_country.h) that the browser page
 * offers. Anything else is worldwide ("XX": passive channels 12-14). Keep in step with COUNTRIES in
 * adapter/web/neopool_link.html (tests/web_test.mjs checks the page's list against this function). */
#define NPL_COUNTRY_CODES "AT AU BE BR CA CH CL CN CO CZ DE DK EE ES FI FR GB GR HK HU IN IS IL IT JP KE KR LI LT LU LV MT MX MY NG NL NO NZ PE PH PL PT SE SG SI SK TH TR TW US ZA XX"

/* The value cyw43_arch_init_with_country() takes (CYW43_COUNTRY(a, b, 0) = a | b << 8). */
static inline uint32_t npl_country_value(const char *c)
{
    const char *p;
    if (c[0] >= 'A' && c[0] <= 'Z' && c[1] >= 'A' && c[1] <= 'Z' && c[2] == 0)
        for (p = NPL_COUNTRY_CODES; *p; p += 3)
            if (p[0] == c[0] && p[1] == c[1]) return (uint32_t)(unsigned char)c[0] | ((uint32_t)(unsigned char)c[1] << 8);
    return (uint32_t)'X' | ((uint32_t)'X' << 8);
}

#endif
