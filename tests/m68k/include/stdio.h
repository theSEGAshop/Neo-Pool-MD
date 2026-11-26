/* minimal stdio for the run68k test image */
#ifndef RT_STDIO_H
#define RT_STDIO_H
int printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int putchar(int c);
#endif
