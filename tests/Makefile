# Host-side determinism check: original core (tests/ref) vs current core (src).
#   make -C tests            build both, run, diff (prints IDENTICAL or the first differences)
#   make -C tests fxcheck    fast fixed-point routines vs the originals, host build (random + edge cases)
#   make -C tests aimcheck   the front end's fine aim (src/fineaim.c): coarse angles = the core's aim_dir
#                            exactly, round trips, accuracy against atan2, asin readout
#   make -C tests ringcheck  the title's ball ring: sprites per scanline over a whole turn
#   make -C tests modes      every game mode's rules (hand-made shots), English pass-through = original
#                            engine, CPU v CPU games in every mode on the real physics
#   make -C tests stats      save banks / checksum / interrupted write, statistics bookkeeping
#   make -C tests m68k       the same harness compiled for the 68000 (ROM compiler + flags, so the inline
#                            asm runs) under the Musashi core, compared with the host original's ref.txt.
#                            Needs Musashi built in $(MUSASHI) (tools/setup_toolchain.sh); takes ~2 minutes.
CC ?= cc
CFLAGS ?= -O2 -std=gnu11 -Wall -Wno-unused-function
ARGS ?= 300 600 40
all: check
.PHONY: all check m68k fxcheck aimcheck ringcheck modes stats clean
sim_ref: sim.c ref/*.c ref/*.h
	$(CC) $(CFLAGS) -Iref -o $@ sim.c ref/physics.c ref/rules.c ref/aim.c ref/cpu.c
sim_opt: sim.c ../src/*.c ../src/*.h
	$(CC) $(CFLAGS) -I../src -o $@ sim.c ../src/physics.c ../src/rules.c ../src/aim.c ../src/cpu.c
check: sim_ref sim_opt
	./sim_ref $(ARGS) > ref.txt
	./sim_opt $(ARGS) > opt.txt
	@if cmp -s ref.txt opt.txt; then echo "IDENTICAL: `grep -c hash ref.txt` scenarios, `tail -1 ref.txt`"; else diff ref.txt opt.txt | head -20; exit 1; fi
aimcheck: aimcheck.c ../src/fineaim.c ../src/fineaim.h ../src/sin16k.h ../src/aim.c
	$(CC) $(CFLAGS) -I../src -o $@ aimcheck.c ../src/fineaim.c ../src/aim.c -lm && ./aimcheck
ringcheck: ringcheck.c ../src/aim.c ../src/aim.h
	$(CC) $(CFLAGS) -I../src -o $@ ringcheck.c ../src/aim.c && ./ringcheck
CORE = ../src/modes.c ../src/physics.c ../src/rules.c ../src/cpu.c ../src/aim.c
modes_test: modes_test.c $(CORE) ../src/*.h
	$(CC) $(CFLAGS) -Wextra -I../src -o $@ modes_test.c $(CORE)
modes: modes_test
	./modes_test
stats_test: stats_test.c ../src/stats.c ../src/tourney.c $(CORE) ../src/*.h
	$(CC) $(CFLAGS) -Wextra -I../src -o $@ stats_test.c ../src/stats.c ../src/tourney.c $(CORE)
stats: stats_test
	./stats_test
title_test: title/title_test.c ../src/title.c ../src/stats.c ../src/items.c ../src/tourney.c $(CORE) ../src/*.h
	$(CC) -std=gnu11 -w -fno-stack-protector -I../inc/host -I../src -o $@ title/title_test.c ../src/stats.c ../src/items.c ../src/tourney.c $(CORE)
title: title_test
	./title_test
MUSASHI ?= /workspace/toolchains/src/Musashi
fxcheck: fxcheck.c ../src/fixed.h ref/fixed.h
	$(CC) $(CFLAGS) -I../src -o $@ fxcheck.c && ./fxcheck 3000000
run68k: m68k/run68k.c
	$(CC) -O2 -I$(MUSASHI) -o $@ m68k/run68k.c $(MUSASHI)/m68kcpu.o $(MUSASHI)/m68kops.o $(MUSASHI)/m68kdasm.o $(MUSASHI)/softfloat/softfloat.o -lm
m68k: run68k sim_ref
	./sim_ref $(ARGS) > ref.txt
	sh m68k/build.sh ../src sim68_opt
	./run68k sim68_opt.bin $(ARGS) > opt68.txt
	@if cmp -s ref.txt opt68.txt; then echo "M68K-IDENTICAL: `grep -c hash ref.txt` scenarios"; else diff ref.txt opt68.txt | head -20; exit 1; fi
clean:
	rm -f sim_ref sim_opt ref.txt opt.txt fxcheck aimcheck ringcheck modes_test stats_test title_test run68k sim68_opt.* opt68.txt
