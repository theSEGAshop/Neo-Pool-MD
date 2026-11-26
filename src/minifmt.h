/* minifmt.h - a very small snprintf for the Neo Geo front end.
 *
 * The C library's snprintf drags in the full printf machinery (floating point, locales, wide characters)
 * and costs tens of thousands of 68000 cycles per call - a text refresh used to spend about a third of
 * every frame in it. This one understands only what the game uses:  %s  %c  %d  %u  %%  with an
 * optional '-' (left-justify) and field width, e.g. "%-16s" or "%-10d".
 * The output is always NUL-terminated and never longer than `size`. */
#ifndef MINIFMT_H
#define MINIFMT_H

#include <stdarg.h>

static int mini_snprintf(char *out, int size, const char *fmt, ...)
{
    va_list ap;
    int n = 0;
    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt != '%') { if (n < size - 1) out[n] = *fmt; n++; continue; }
        fmt++;
        int left = 0, width = 0;
        if (*fmt == '-') { left = 1; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') { width = width * 10 + (*fmt - '0'); fmt++; }
        char num[12];
        const char *s = num;
        int len;
        switch (*fmt) {
        case 's': s = va_arg(ap, const char *); for (len = 0; s[len]; len++) ; break;
        case 'c': num[0] = (char)va_arg(ap, int); len = 1; break;
        case 'd': case 'u': {
            long v = *fmt == 'd' ? (long)va_arg(ap, int) : (long)va_arg(ap, unsigned);
            unsigned long u = v < 0 ? (unsigned long)-v : (unsigned long)v;
            char tmp[12]; int k = 0;
            do { tmp[k++] = (char)('0' + (u % 10)); u /= 10; } while (u);
            len = 0;
            if (v < 0) num[len++] = '-';
            while (k) num[len++] = tmp[--k];
            break;
        }
        case '%': num[0] = '%'; len = 1; break;
        default:  num[0] = *fmt; len = 1; if (!*fmt) fmt--; break;       /* unknown: print it, never run off the end */
        }
        if (!left) for (int p = len; p < width; p++) { if (n < size - 1) out[n] = ' '; n++; }
        for (int i = 0; i < len; i++) { if (n < size - 1) out[n] = s[i]; n++; }
        if (left) for (int p = len; p < width; p++) { if (n < size - 1) out[n] = ' '; n++; }
    }
    va_end(ap);
    if (size > 0) out[n < size - 1 ? n : size - 1] = 0;
    return n;
}

#endif
