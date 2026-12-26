/* linetest.h - LINE TEST: the link adapter's six wires, one at a time (OPTIONS > LINK TEST > START). The console pulls
 * one line in a pattern the adapter knows and the adapter answers on that same line, for a time that says which line it
 * heard; no other wire is needed. The adapter's half and the pattern: MD-Link's linetest.h (firmware test 10 or later).
 * No hardware here: time in ms and the lines go in, the lines to pull come out. Lines: 0-3 D0-D3, 4 TR, 5 TH. */
#ifndef LINETEST_H
#define LINETEST_H
#include <stdint.h>
#include <stdbool.h>

#define LT6 6
enum { LR_NONE, LR_OK, LR_DEAD, LR_LOOSE, LR_CROSSED, LR_JOINED, LR_STUCK };
typedef struct {
    uint8_t line, step, joined, idle;
    uint32_t at, fell, let_go;
    struct { uint8_t res, other, cross_n; uint16_t ok, tries; } r[LT6];
    uint16_t rounds;
} lines_t;

void lines_init(lines_t *t);
uint8_t lines_frame(lines_t *t, uint32_t now_ms, uint8_t high);   /* once a frame; high: bit = 1 the line reads high. Returns the lines to pull low */
#endif
