/* rt.c - the few C library functions tests/sim.c needs, for the run68k image (no newlib). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PORT_PUTC (*(volatile unsigned char *)0xFFFFF0)
/* the .bss is in the loaded image's address range (run68k clears all RAM), so no clearing loop */
int putchar(int c) { PORT_PUTC = (unsigned char)c; return c; }
void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { unsigned char *p = d; const unsigned char *q = s; while (n--) *p++ = *q++; return d; }
int memcmp(const void *a, const void *b, size_t n)
{ const unsigned char *p = a, *q = b; for (; n; n--, p++, q++) if (*p != *q) return *p - *q; return 0; }
int atoi(const char *s) { int v = 0, neg = 0; if (*s == '-') { neg = 1; s++; } while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0'); return neg ? -v : v; }
static void out_num(unsigned long u, int base, int upper, int width, int zero, int neg)
{
    char tmp[16]; int k = 0;
    const char *dg = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do { tmp[k++] = dg[u % (unsigned)base]; u /= (unsigned)base; } while (u);
    int len = k + neg;
    if (neg && zero) putchar('-');
    for (; len < width; len++) putchar(zero ? '0' : ' ');
    if (neg && !zero) putchar('-');
    while (k) putchar(tmp[--k]);
}
int printf(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt != '%') { putchar(*fmt); continue; }
        fmt++;
        int zero = 0, width = 0, lng = 0;
        if (*fmt == '0') { zero = 1; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        if (*fmt == 'l') { lng = 1; fmt++; }
        switch (*fmt) {
        case 'd': { long v = lng ? va_arg(ap, long) : va_arg(ap, int); out_num(v < 0 ? 0ul - (unsigned long)v : (unsigned long)v, 10, 0, width, zero, v < 0); break; }
        case 'u': out_num(lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned), 10, 0, width, zero, 0); break;
        case 'x': out_num(lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned), 16, 0, width, zero, 0); break;
        case 'X': out_num(lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned), 16, 1, width, zero, 0); break;
        case 's': { const char *s = va_arg(ap, const char *); while (*s) putchar(*s++); break; }
        case 'c': putchar(va_arg(ap, int)); break;
        default: putchar(*fmt); break;
        }
    }
    va_end(ap);
    return 0;
}
