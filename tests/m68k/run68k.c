/* run68k - run a flat 68000 binary under the Musashi CPU core (cycle counts per the 68000 timing tables).
 * Used by tests/Makefile to execute tests/sim.c compiled for the 68000 with the ROM's compiler and flags,
 * so the hand-written asm in src/fixed.h is checked against the original core on the real instruction set.
 *   run68k image.bin [args...]           run; image prints through a byte port, exits through another
 *   run68k -p syms.txt image.bin [args]  also print where the cycles went (by function, from `nm -n`)
 * Memory: 16 MB flat RAM at 0. Ports: write byte 0xFFFFF0 = putchar, write long 0xFFFFF4 = exit(code),
 * write long 0xFFFFF8 = 1/0 start/stop the "timed" cycle counter (reported at exit). Args are stored from
 * 0xF00000: argc, then the argv pointers, then the strings. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"

static unsigned char mem[1 << 24];
static int done = 0, exit_code = 0;
static int timing = 0;
static unsigned long long timed_cycles = 0, timed_calls = 0, win_cycles = 0, win_max = 0, win_over[4];
static const unsigned long long win_lim[4] = { 60000, 90000, 127840, 255680 };

#define RD8(a)  (mem[(a) & 0xFFFFFF])
unsigned int m68k_read_memory_8(unsigned int a)  { return RD8(a); }
unsigned int m68k_read_memory_16(unsigned int a) { return (RD8(a) << 8) | RD8(a + 1); }
unsigned int m68k_read_memory_32(unsigned int a) { return (m68k_read_memory_16(a) << 16) | m68k_read_memory_16(a + 2); }
unsigned int m68k_read_disassembler_8(unsigned int a)  { return m68k_read_memory_8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }
static void port(unsigned int a, unsigned int v)
{
    a &= 0xFFFFFF;
    if (a == 0xFFFFF0) { putchar((int)(v & 0xFF)); return; }
    if (a == 0xFFFFF4) { done = 1; exit_code = (int)v; m68k_end_timeslice(); return; }
    if (a == 0xFFFFF8) {
        if (v) { timed_calls++; win_cycles = 0; }
        else if (timing) {
            if (getenv("RUN68K_WINDOWS")) fprintf(stderr, "window %llu: %llu cycles\n", timed_calls, win_cycles);
            if (win_cycles > win_max) win_max = win_cycles;
            for (int k = 0; k < 4; k++) if (win_cycles > win_lim[k]) win_over[k]++;
        }
        timing = (int)v; m68k_end_timeslice(); return;
    }
}
void m68k_write_memory_8(unsigned int a, unsigned int v)
{ if ((a & 0xFFFFFF) >= 0xFFFFF0) { port(a, v); return; } mem[a & 0xFFFFFF] = (unsigned char)v; }
void m68k_write_memory_16(unsigned int a, unsigned int v)
{ m68k_write_memory_8(a, v >> 8); m68k_write_memory_8(a + 1, v & 0xFF); }
void m68k_write_memory_32(unsigned int a, unsigned int v)
{ if ((a & 0xFFFFFF) >= 0xFFFFF0) { port(a, v); return; } m68k_write_memory_16(a, v >> 16); m68k_write_memory_16(a + 2, v & 0xFFFF); }

typedef struct { unsigned addr; char name[64]; unsigned long long cyc; } sym_t;
static sym_t syms[4096]; static int nsyms;
static unsigned long long pcc[0x40000 / 2];     /* cycles per instruction address (first 256 KB) */
static int sym_of(unsigned pc)
{
    int lo = 0, hi = nsyms - 1, r = -1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (syms[m].addr <= pc) { r = m; lo = m + 1; } else hi = m - 1; }
    return r;
}
static int cmpcyc(const void *a, const void *b)
{ const sym_t *x = a, *y = b; return x->cyc < y->cyc ? 1 : x->cyc > y->cyc ? -1 : 0; }

int main(int argc, char **argv)
{
    const char *symf = NULL;
    int ai = 1;
    if (ai < argc && !strcmp(argv[ai], "-p")) { symf = argv[ai + 1]; ai += 2; }
    if (ai >= argc) { fprintf(stderr, "usage: run68k [-p syms] image.bin [args]\n"); return 2; }
    FILE *f = fopen(argv[ai], "rb");
    if (!f) { perror(argv[ai]); return 2; }
    size_t n = fread(mem, 1, 0xE00000, f); fclose(f);
    (void)n;
    /* arguments */
    unsigned p = 0xF00000, s = 0xF00100; int na = argc - ai;
    mem[p] = 0; mem[p+1] = 0; mem[p+2] = (unsigned char)(na >> 8); mem[p+3] = (unsigned char)na;
    for (int k = 0; k < na; k++) {
        unsigned q = p + 4 + 4 * (unsigned)k;
        mem[q] = (unsigned char)(s >> 24); mem[q+1] = (unsigned char)(s >> 16); mem[q+2] = (unsigned char)(s >> 8); mem[q+3] = (unsigned char)s;
        size_t l = strlen(argv[ai + k]) + 1; memcpy(mem + s, argv[ai + k], l); s += (unsigned)l;
    }
    if (symf) {
        FILE *sf = fopen(symf, "r"); char line[256];
        while (sf && fgets(line, sizeof line, sf) && nsyms < 4096) {
            unsigned a; char ty, nm[200];
            if (sscanf(line, "%x %c %199s", &a, &ty, nm) == 3 && (ty == 'T' || ty == 't')) {
                syms[nsyms].addr = a; snprintf(syms[nsyms].name, 64, "%s", nm); nsyms++;
            }
        }
        if (sf) fclose(sf);
    }
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_pulse_reset();
    unsigned long long total = 0;
    while (!done) {
        if (symf || timing) {
            unsigned pc = m68k_get_reg(NULL, M68K_REG_PC);
            int c = m68k_execute(1);
            total += (unsigned)c;
            if (timing) { timed_cycles += (unsigned)c; win_cycles += (unsigned)c; }
            if (symf && timing) {             /* profile only inside the timed windows */
                int k = sym_of(pc); if (k >= 0) syms[k].cyc += (unsigned)c;
                if (pc < 0x40000) pcc[pc / 2] += (unsigned)c;
            }
        } else {
            total += (unsigned)m68k_execute(100000);
        }
        if (total > 4000000000000ull) { fprintf(stderr, "run68k: cycle limit\n"); return 3; }
    }
    fflush(stdout);
    fprintf(stderr, "run68k: %llu cycles", total);
    if (timed_calls) fprintf(stderr, ", timed %llu cycles in %llu windows (%.0f per window)", timed_cycles, timed_calls,
                             (double)timed_cycles / (double)timed_calls);
    fprintf(stderr, "\n");
    if (timed_calls)
        fprintf(stderr, "run68k: worst window %llu cycles; windows over 60k %llu, 90k %llu, 1 frame (127840) %llu, 2 frames %llu\n",
                win_max, win_over[0], win_over[1], win_over[2], win_over[3]);
    if (symf) {
        qsort(syms, (size_t)nsyms, sizeof syms[0], cmpcyc);
        for (int k = 0; k < nsyms && k < 25 && syms[k].cyc; k++)
            fprintf(stderr, "  %5.1f%%  %12llu  %s\n", 100.0 * (double)syms[k].cyc / (double)timed_cycles, syms[k].cyc, syms[k].name);
        FILE *pf = fopen("/tmp/run68k_pcs.txt", "w");      /* per-address cycles, for annotating a disassembly */
        for (unsigned a = 0; pf && a < 0x40000 / 2; a++) if (pcc[a]) fprintf(pf, "%x %llu\n", a * 2, pcc[a]);
        if (pf) fclose(pf);
    }
    return exit_code;
}
