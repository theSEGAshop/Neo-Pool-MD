#!/usr/bin/env python3
"""Rough XGM2 size of VGM files, from how XGM2 encodes each command (FM and PSG in separate streams, a wait
byte per stream per frame with events, PSG volume 1 byte, FM key 1 byte, FM TL 2 bytes, FM frequency 3 bytes a
note, other FM register writes about 1 byte each). Calibrated against a real build
(2026-11-26: 91 songs, ROM 1,966,080 bytes): SGDK's converter packs about 6 times tighter than the command count
alone suggests, so the total is scaled by CAL.   python3 tools/xgm2_estimate.py files...
"""
import sys, struct, os
CAL = 0.163                       # real XGM2 bytes / command-count estimate, from that build

def estimate(path):
    d = open(path, 'rb').read(); rel = struct.unpack('<I', d[0x34:0x38])[0]; i = 0x34 + rel if rel else 0x40
    size = 0; fm_frame = psg_frame = False
    while i < len(d):
        b = d[i]
        if b in (0x52, 0x53):
            r = d[i + 1]; fm_frame = True
            size += 1.5 if 0xA0 <= r <= 0xA6 else 1 if r == 0x28 else 2 if 0x40 <= r <= 0x4F else 1
            i += 3
        elif b == 0x50: size += 1; psg_frame = True; i += 2
        elif b in (0x61, 0x62, 0x63) or 0x70 <= b <= 0x7F:
            size += fm_frame + psg_frame; fm_frame = psg_frame = False
            i += 3 if b == 0x61 else 1
        elif b == 0x66: break
        else: i += 1
    return int((size + 256) * CAL)
if __name__ == '__main__':
    tot = 0
    for f in sys.argv[1:]:
        e = estimate(f); tot += e
        if len(sys.argv) < 6: print('%-28s VGM %7d  XGM2 about %7d (%.2f)' % (os.path.basename(f), os.path.getsize(f), e, e / os.path.getsize(f)))
    print('total XGM2 about %.2f MB for %d songs' % (tot / 1e6, len(sys.argv) - 1))
