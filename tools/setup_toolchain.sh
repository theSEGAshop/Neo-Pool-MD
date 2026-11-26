#!/bin/sh
# Reproduce the Linux SGDK toolchain used for this project (Debian 13 / trixie tested).
# Everything goes under $TC (default /workspace/toolchains), outside the project.
#   - binutils 2.42 + GCC 14.2 for m68k-elf (C only, no newlib), default CPU 68000
#   - SGDK v2.00 with libmd.a rebuilt by that GCC
#   - Genesis Plus GX libretro core + tools/mdshot.c (headless screenshots)
set -e
TC=${TC:-/workspace/toolchains}
P=$TC/m68k-elf-gcc14
HERE=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p $TC/src && cd $TC/src

sudo apt-get install -y default-jre-headless build-essential git curl libgmp-dev libmpfr-dev libmpc-dev texinfo bison flex python3-pil

[ -f binutils-2.42.tar.xz ] || curl -sSLO https://ftp.gnu.org/gnu/binutils/binutils-2.42.tar.xz
[ -f gcc-14.2.0.tar.xz ]    || curl -sSLO https://ftp.gnu.org/gnu/gcc/gcc-14.2.0/gcc-14.2.0.tar.xz
[ -d binutils-2.42 ] || tar xf binutils-2.42.tar.xz
[ -d gcc-14.2.0 ]    || tar xf gcc-14.2.0.tar.xz

mkdir -p b-bin14 && cd b-bin14
../binutils-2.42/configure --target=m68k-elf --prefix=$P --disable-nls --disable-werror --enable-plugins --enable-lto
make -j"$(nproc)" && make install
cd .. && mkdir -p b-gcc14 && cd b-gcc14
PATH=$P/bin:$PATH ../gcc-14.2.0/configure --target=m68k-elf --prefix=$P --enable-languages=c --disable-nls \
  --disable-libssp --disable-threads --disable-shared --disable-multilib --with-cpu=68000 --without-headers \
  --enable-lto --disable-libquadmath
PATH=$P/bin:$PATH make -j"$(nproc)" all-gcc all-target-libgcc
PATH=$P/bin:$PATH make install-gcc install-target-libgcc
# ar/nm need the LTO plugin to index SGDK's LTO objects
mkdir -p $P/lib/bfd-plugins && ln -sf $P/libexec/gcc/m68k-elf/14.2.0/liblto_plugin.so $P/lib/bfd-plugins/
# no newlib: give <stdint.h> GCC's freestanding types (int32_t = long, same as SGDK's s32)
mkdir -p $P/m68k-elf/include
printf '/* No newlib on this bare toolchain: use GCC freestanding fixed-width types. */\n#include <stdint-gcc.h>\n' > $P/m68k-elf/include/stdint.h

# SGDK v2.00, libmd.a rebuilt with this GCC
cd $TC
[ -d SGDK ] || git clone --depth 1 --branch v2.00 https://github.com/Stephane-D/SGDK.git SGDK
cd SGDK
[ -f lib/libmd.orig.a ] || cp lib/libmd.a lib/libmd.orig.a
# The Z80 sound drivers (.s80) need sjasm, which SGDK only ships for Windows. They are plain Z80
# binaries, so reuse the objects from SGDK's prebuilt libmd.a instead of assembling them.
mkdir -p /tmp/sgdk-drv && (cd /tmp/sgdk-drv && ar x $TC/SGDK/lib/libmd.orig.a drv_xgm.o drv_null.o drv_xgm2.o drv_dpcm2.o drv_pcm4.o drv_pcm.o minimus_drv.o)
for f in $(find src -name '*.s80'); do cp /tmp/sgdk-drv/$(basename $f .s80).o ${f%.s80}.o; done
touch $(find src -name '*.o')
GDK=$PWD PATH=$P/bin:$PATH make -f makelib.gen -j"$(nproc)" release

# headless emulator for screenshots
cd $TC
[ -d gpgx ] || git clone --depth 1 https://github.com/libretro/Genesis-Plus-GX.git gpgx
make -C gpgx -f Makefile.libretro -j"$(nproc)"
cc -O2 -o $TC/mdshot $HERE/tools/mdshot.c -ldl -I gpgx/libretro/libretro-common/include
echo "toolchain ready in $TC"
