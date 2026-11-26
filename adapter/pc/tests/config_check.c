/* config_check.c - reads a settings block the way the firmware does (adapter/pico/main.c config_ok). */
#include <stdio.h>
#include <stddef.h>
#include "config.h"
int main(int argc, char **argv)
{
    unsigned char buf[256];
    FILE *f = fopen(argv[1], "rb");
    if (!f || fread(buf, 1, 256, f) != 256) { printf("NOFILE\n"); return 1; }
    const npl_config_t *c = (const npl_config_t *)buf;
    uint32_t s = 0;
    for (size_t i = 0; i < offsetof(npl_config_t, sum); i++) s += buf[i];
    if (c->magic != CONFIG_MAGIC || c->version != CONFIG_VERSION || s != c->sum) { printf("BAD\n"); return 0; }
    printf("OK %s|%s|%s|%u|%s|%s\n", c->ssid, c->pass, c->server, c->port, c->room, c->name);
    return 0;
}
