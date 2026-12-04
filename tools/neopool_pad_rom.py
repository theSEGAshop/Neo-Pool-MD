#!/usr/bin/env python3
"""neopool_pad_rom.py - pad a Neo-Pool MD (Mega Drive / Genesis) ROM up to 2 MB.

Any ROM smaller than 2 MB is padded to exactly 2 MB (2,097,152 bytes), so the flash cart treats it the
same way every time. 2 MB is the limit for the game: its save memory (SRAM) sits at the 2 MB mark, and on
a ROM up to 2 MB it is simply always there (no switching it in and out over game data). A ROM that is
already 2 MB is left as it is; one bigger is refused (padding can't make it smaller): trim the game.
(--size can still pad to anything up to 3 MB.)

The padding is 0xFF bytes (what an empty flash chip holds). The ROM header is kept correct for the new size:
the "ROM end" address (header offset 0x1A4) becomes 0x1FFFFF and the checksum (0x18E) is worked out again.
Nothing else in the header is touched, so the save (SRAM) settings stay exactly as the build made them.

The original file is never changed unless you ask (--in-place). By default the padded copy is written next
to it with "_2MB" added to the name: rom.bin -> rom_2MB.bin.

Use:
  Drag the ROM onto neopool_pad_rom.bat (Windows), or:
  python neopool_pad_rom.py rom.bin                    -> rom_2MB.bin
  python neopool_pad_rom.py rom.bin -o neopool.bin     -> neopool.bin
  python neopool_pad_rom.py rom.bin --in-place         -> pads rom.bin itself
  python neopool_pad_rom.py rom.bin --size 3           -> pads to 3 MB instead (any size up to 3 MB)
"""
import argparse
import os
import struct
import sys

MB = 1024 * 1024
LIMIT = 3 * MB                     # the biggest this tool will ever make
PAD = 0xFF

HDR_CONSOLE = 0x100                # "SEGA ..." (16 bytes)
HDR_CHECKSUM = 0x18E               # 16-bit, big-endian: the words from 0x200 to the end, added up
HDR_ROM_START = 0x1A0              # 32-bit, big-endian
HDR_ROM_END = 0x1A4                # 32-bit, big-endian: the last byte of the ROM


def checksum(data):
    """The Mega Drive checksum: every 16-bit big-endian word from 0x200 to the end, added up (16 bits)."""
    body = data[0x200:]
    if len(body) % 2:
        body = body + bytes([PAD])
    total = 0
    for (w,) in struct.iter_unpack(">H", body):
        total += w
    return total & 0xFFFF


def parse_size(text):
    """'3', '2.5', '3MB', '3145728' -> bytes"""
    t = text.strip().upper().replace(" ", "")
    for suffix, mult in (("MB", MB), ("M", MB), ("KB", 1024), ("K", 1024)):
        if t.endswith(suffix):
            return int(round(float(t[: -len(suffix)]) * mult))
    v = float(t)
    return int(round(v * MB)) if v <= 64 else int(v)      # small numbers are megabytes, big ones bytes


def pad(rom, target):
    """The padded ROM and a list of what was done. Raises ValueError if it can't be padded."""
    notes = []
    size = len(rom)
    if size == 0:
        raise ValueError("the file is empty")
    if size > target:
        raise ValueError("the ROM is %s, bigger than %s: it can't be padded down. "
                         "(Make the game smaller, or pad to a bigger size.)" % (human(size), human(target)))
    is_md = size >= 0x200 and rom[HDR_CONSOLE:HDR_CONSOLE + 4] in (b"SEGA", b" SEG")
    if not is_md:
        notes.append("WARNING: no 'SEGA' at 0x100 - this doesn't look like a Mega Drive ROM. "
                     "Padded anyway; the header was left alone.")
    out = bytearray(rom) + bytes([PAD]) * (target - size)
    if is_md:
        old_end = struct.unpack_from(">I", out, HDR_ROM_END)[0]
        old_sum = struct.unpack_from(">H", out, HDR_CHECKSUM)[0]
        start = struct.unpack_from(">I", out, HDR_ROM_START)[0]
        struct.pack_into(">I", out, HDR_ROM_END, target - 1)
        new_sum = checksum(out)
        struct.pack_into(">H", out, HDR_CHECKSUM, new_sum)
        notes.append("Header: ROM end 0x%06X -> 0x%06X (start 0x%06X), checksum 0x%04X -> 0x%04X"
                     % (old_end, target - 1, start, old_sum, new_sum))
    if size == target:
        notes.append("The ROM was already %s: no padding needed (header checked)." % human(target))
    else:
        notes.append("Padded %s -> %s (%s bytes of 0x%02X added)." % (human(size), human(target), format(target - size, ","), PAD))
    return bytes(out), notes


def human(n):
    return "%.2f MB (%s bytes)" % (n / MB, format(n, ","))


def main(argv=None):
    ap = argparse.ArgumentParser(description="Pad a Neo-Pool MD ROM up to 2 MB (or any size up to 3 MB).")
    ap.add_argument("rom", help="the ROM to pad (e.g. out\\rom.bin)")
    ap.add_argument("-o", "--output", help="where to write the padded ROM (default: <name>_2MB<ext> next to it)")
    ap.add_argument("--in-place", action="store_true", help="pad the ROM file itself instead of writing a copy")
    ap.add_argument("--size", default="2", help="the size to pad to, up to 3 MB: 2, 2.5, 3MB, 2097152 ... (default 2 MB)")
    ap.add_argument("--pause", action="store_true", help=argparse.SUPPRESS)   # the .bat: keep the window open
    a = ap.parse_args(argv)

    def finish(code):
        if a.pause:
            input("\nPress Enter to close...")
        return code

    try:
        target = parse_size(a.size)
    except ValueError:
        print("ERROR: --size %r isn't a size (try 2, 2.5 or 3MB)." % a.size)
        return finish(2)
    if target > LIMIT:
        print("ERROR: %s is over the 3 MB limit this tool keeps to." % human(target))
        return finish(2)
    if target % 2:
        print("ERROR: the size must be an even number of bytes.")
        return finish(2)

    src = a.rom
    if not os.path.isfile(src):
        print("ERROR: can't find %s" % src)
        return finish(1)
    with open(src, "rb") as f:
        rom = f.read()
    try:
        out, notes = pad(rom, target)
    except ValueError as e:
        print("ERROR: %s" % e)
        return finish(1)

    if a.in_place:
        dst = src
    elif a.output:
        dst = a.output
    else:
        base, ext = os.path.splitext(src)
        label = ("%gMB" % (target / MB)).replace(".", "_")
        dst = "%s_%s%s" % (base, label, ext or ".bin")
    tmp = dst + ".tmp"
    with open(tmp, "wb") as f:                 # write the whole file first, then swap it in
        f.write(out)
    os.replace(tmp, dst)

    print("Neo-Pool MD ROM padder")
    print("  in:  %s  (%s)" % (src, human(len(rom))))
    print("  out: %s  (%s)" % (dst, human(len(out))))
    for n in notes:
        print("  " + n)
    print("Done.")
    return finish(0)


if __name__ == "__main__":
    sys.exit(main())
