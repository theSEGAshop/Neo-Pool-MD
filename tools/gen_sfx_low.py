#!/usr/bin/env python3
"""Quiet copies of the sound effects for Options > Music > SOUND EFFECTS: LOW.

SGDK's XGM2 driver has no volume control for PCM, so LOW plays these instead: every res/sfx/*.wav
scaled to 40% (about -8 dB) around the 8-bit centre, TPDF-dithered, written to res/sfx/low/.
Run after tools/gen_sfx.py:  python3 tools/gen_sfx_low.py   (deterministic)"""
import os, wave, glob
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'res', 'sfx')
DST = os.path.join(SRC, 'low')
GAIN = 0.4

def main():
    os.makedirs(DST, exist_ok=True)
    rng = np.random.default_rng(1234)
    n = 0
    for p in sorted(glob.glob(os.path.join(SRC, '*.wav'))):
        with wave.open(p) as w:
            params = w.getparams()
            x = np.frombuffer(w.readframes(w.getnframes()), np.uint8).astype(float) - 128
        assert params.sampwidth == 1 and params.nchannels == 1, p
        y = x * GAIN + rng.uniform(-0.5, 0.5, len(x)) + rng.uniform(-0.5, 0.5, len(x))
        q = np.clip(np.round(y) + 128, 0, 255).astype(np.uint8)
        with wave.open(os.path.join(DST, os.path.basename(p)), 'wb') as w:
            w.setparams(params)
            w.writeframes(q.tobytes())
        n += 1
    print('%d quiet sound effects in res/sfx/low/' % n)

if __name__ == '__main__':
    main()
