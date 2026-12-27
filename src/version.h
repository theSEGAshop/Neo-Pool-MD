/* The game's version, shown in the bottom right of the title screen. Raise it with each release:
 * MAJOR.MINOR.FIX (1.0.0 = the finished game). */
#ifndef NP_VERSION_H
#define NP_VERSION_H
/* NP_LINKDBG (EXTRA_FLAGS=-DNP_LINKDBG): the debug build - the link recorder (linkdbg.h), the stress test
 * (stress.inc), debug mode from power-on. Two consoles must both run the same build. */
#ifdef NP_LINKDBG
#define NP_VERSION "V1.1.3-11 DEBUG"
#else
#define NP_VERSION "V1.1.3-11"
#endif
#endif
