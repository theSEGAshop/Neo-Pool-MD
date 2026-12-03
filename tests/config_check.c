/* config_check.c - reads a settings block made by the browser page (stdin) and prints it as the
 * adapter's firmware sees it, so tests/web_test.mjs can check the page's layout against config.h. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "../adapter/pico/config.h"

int main(void)
{
    unsigned char b[256];
    npl_config_t c;
    uint32_t sum = 0;
    if (fread(b, 1, sizeof b, stdin) != sizeof b) return 2;
    memcpy(&c, b, sizeof c);
    for (size_t i = 0; i < offsetof(npl_config_t, sum); i++) sum += b[i];
    printf("{\"size\":%u,\"magic\":%u,\"version\":%u,\"ssid\":\"%s\",\"pass\":\"%s\",\"broker\":\"%s\","
           "\"port\":%u,\"id\":\"%s\",\"name\":\"%s\",\"sumok\":%d,\"country\":\"%s\",\"cval\":%u,\"wsec\":%u,\"key\":\"",
           (unsigned)sizeof c, (unsigned)c.magic, c.version, c.ssid, c.pass, c.broker, c.port, c.id, c.name,
           sum == c.sum, c.country, (unsigned)npl_country_value(c.country), c.wsec);
    for (int i = 0; i < 16; i++) printf("%02x", c.key[i]);
    printf("\"}\n");
    return 0;
}
