#!/usr/bin/env python3
"""Level report for WAV files: duration, peak and RMS (dBFS), clipped samples, longest silence."""
import sys, wave
import numpy as np
for path in sys.argv[1:]:
    with wave.open(path) as w:
        n, ch, sw, fs = w.getnframes(), w.getnchannels(), w.getsampwidth(), w.getframerate()
        raw = w.readframes(n)
    x = (np.frombuffer(raw, np.uint8).astype(float) - 128) / 128 if sw == 1 else np.frombuffer(raw, '<i2').astype(float) / 32768
    x = x.reshape(-1, ch).mean(axis=1) if ch > 1 else x
    peak = np.max(np.abs(x)) + 1e-12
    rms = np.sqrt(np.mean(x ** 2)) + 1e-12
    clip = int(np.sum(np.abs(x) > 0.999))
    blk = max(1, fs // 20)                                  # 50 ms blocks below -60 dBFS = silence
    e = np.array([np.sqrt(np.mean(x[i:i + blk] ** 2)) for i in range(0, len(x) - blk + 1, blk)]) if len(x) >= blk else np.array([rms])
    run = best = 0
    for v in e:
        run = run + 1 if v < 1e-3 else 0
        best = max(best, run)
    print('%-42s %6.2f s  peak %6.1f dBFS  rms %6.1f dBFS  clipped %5d  longest silence %.2f s' %
          (path, len(x) / fs, 20 * np.log10(peak), 20 * np.log10(rms), clip, best * blk / fs))
