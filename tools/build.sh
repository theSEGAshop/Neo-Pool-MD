#!/bin/sh
# Build out/rom.bin with the toolchain from tools/setup_toolchain.sh.  Usage: tools/build.sh [clean|debug]
TC=${TC:-/workspace/toolchains}
export GDK=${GDK:-$TC/SGDK}
export PATH=$TC/m68k-elf-gcc14/bin:$PATH
cd "$(dirname "$0")/.." || exit 1
# SGDK's makefile does not track headers: rebuild the title when its generated art changed
[ out/src/title.o -nt res/title_art.h ] || rm -f out/src/title.o
# ...nor every resource file: rebuild the resources when any of them is newer than resources.o
[ -f out/res/resources.o ] && [ -n "$(find res -newer out/res/resources.o -type f)" ] && rm -f out/res/resources.o
exec make -f "$GDK/makefile.gen" "${@:-release}"
