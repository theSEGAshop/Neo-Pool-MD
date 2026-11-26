#!/bin/sh
# Build tests/sim.c for the 68000 (same GCC and optimisation flags as the ROM's release build) against one
# copy of the core, as a flat image for run68k.   Usage: m68k/build.sh <core dir> <out prefix>
TC=${TC:-/workspace/toolchains}
B=$TC/m68k-elf-gcc14/bin
F="-m68000 -O3 -fomit-frame-pointer -fno-web -fno-gcse -fno-unit-at-a-time -flto -fuse-linker-plugin -fno-builtin -fms-extensions -std=gnu11 -w"
cd "$(dirname "$0")/.." || exit 1
$B/m68k-elf-gcc $F -Im68k/include -I"$1" -nostdlib -Wl,--no-warn-rwx-segments -T m68k/link.ld -o "$2.elf" \
    m68k/crt0.s m68k/rt.c sim.c "$1"/physics.c "$1"/rules.c "$1"/aim.c "$1"/cpu.c -lgcc || exit 1
$B/m68k-elf-objcopy -O binary "$2.elf" "$2.bin" && $B/m68k-elf-nm -n "$2.elf" > "$2.sym"
