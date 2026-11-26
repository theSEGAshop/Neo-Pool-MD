#!/usr/bin/env python3
"""Neo-Pool sound effects, synthesised from scratch (no recorded samples), for SGDK's XGM2 driver.

Physically-motivated models, rendered at 4x the playback rate and band-limited down to 13300 Hz:
  * ball-ball click: phenolic balls. A Hertzian contact (a half-sine force pulse whose length shrinks
    as the impact gets harder: about 0.35 ms soft, 0.12 ms hard) excites the balls' high bending modes
    (damped sinusoids; at 13.3 kHz only the 2-6.5 kHz ones survive) plus a short air 'tock'.
  * cue strike: a leather tip (longer, softer contact) on the cue ball; the shaft's low wooden modes
    and, for harder shots, a sharper crack.
  * cushion: rubber nose (a soft, low-passed thump) and the wooden rail/frame modes (100-400 Hz).
  * pocket: the jaw knock, then the ball dropping and bouncing in the pocket (contacts at geometrically
    shrinking intervals and strengths) with a low cup resonance.
  * ball return: rumble of a ball rolling down the return channel (noise amplitude-modulated at the
    ball's rotation rate, band-passed), ending in a clack against the waiting balls.
  * UI: menu tick, change, select chime (two-operator FM bell), a soft foul cue, and a frame-win jingle.
Every sound gets a few millisecond-scale early reflections (a small room). Deterministic (fixed seed).
Output: res/sfx/*.wav, 8-bit unsigned mono at 13300 Hz (TPDF-dithered), the format XGM2 plays.
"""
import os, wave
import numpy as np
from scipy import signal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'res', 'sfx')
FS_OUT = 13300
OS = 4
FS = FS_OUT * OS
rng = np.random.default_rng(1234)

def t_axis(dur):
    return np.arange(int(dur * FS)) / FS

def half_sine_pulse(width):
    n = max(2, int(width * FS))
    return np.sin(np.pi * np.arange(n) / n)

def modes(dur, freqs, decays, amps, phase_rand=True):
    t = t_axis(dur)
    y = np.zeros_like(t)
    for f, d, a in zip(freqs, decays, amps):
        ph = rng.uniform(0, 2 * np.pi) if phase_rand else 0.0
        y += a * np.exp(-t / d) * np.sin(2 * np.pi * f * t + ph)
    return y

def excite(force, resp):
    return signal.fftconvolve(force, resp)[:len(resp)]

def bandpass(x, lo, hi, order=2):
    sos = signal.butter(order, [lo, hi], btype='band', fs=FS, output='sos')
    return signal.sosfilt(sos, x)

def lowpass(x, fc, order=2):
    return signal.sosfilt(signal.butter(order, fc, fs=FS, output='sos'), x)

def highpass(x, fc, order=2):
    return signal.sosfilt(signal.butter(order, fc, btype='high', fs=FS, output='sos'), x)

def room(x, amount=0.18):
    """A few early reflections (table, floor, walls) and a short diffuse tail."""
    y = x.copy()
    for ms, g in ((3.1, 0.45), (5.3, 0.3), (8.9, 0.22), (13.7, 0.15), (21.0, 0.1), (29.0, 0.07)):
        k = int(ms * 1e-3 * FS)
        if k < len(x):
            y[k:] += amount * g * 3 * lowpass(x, 4000)[:len(x) - k]
    tail = rng.standard_normal(int(0.12 * FS)) * np.exp(-np.arange(int(0.12 * FS)) / (0.03 * FS))
    y = y + amount * 0.25 * signal.fftconvolve(lowpass(x, 3000), tail)[:len(x)] / np.sqrt(len(tail))
    return y

def pad(x, dur):
    n = int(dur * FS)
    return np.pad(x, (0, max(0, n - len(x))))[:n]

def fade_tail(x, ms=8):
    n = min(len(x), int(ms * 1e-3 * FS))
    x[-n:] *= np.linspace(1, 0, n)
    return x

def write(name, x, peak):
    """Band-limit to 13300 Hz, normalise to `peak` (fraction of full scale), dither to 8 bits."""
    x = signal.resample_poly(x, 1, OS)
    x = x - np.mean(x[:16]) if len(x) > 16 else x
    m = np.max(np.abs(x))
    if m > 0:
        x = x / m * peak
    q = x * 127 + (rng.uniform(-0.5, 0.5, len(x)) + rng.uniform(-0.5, 0.5, len(x)))
    u8 = np.clip(np.round(q) + 128, 0, 255).astype(np.uint8)
    with wave.open(os.path.join(OUT, name + '.wav'), 'wb') as w:
        w.setnchannels(1); w.setsampwidth(1); w.setframerate(FS_OUT); w.writeframes(u8.tobytes())
    return len(u8)

# ----------------------------------------------------------------------------- the sounds
def ball_click(v):
    """v: impact strength 0..1"""
    width = 0.00035 - 0.00023 * v                     # Hertz contact: harder = shorter = brighter
    f = half_sine_pulse(width)
    dur = 0.11
    # phenolic resin sphere: the audible high modes (shifted slightly per variant), and a short 'tock'
    det = 1 + rng.uniform(-0.02, 0.02)
    r = modes(dur, [2950 * det, 3870 * det, 4720 * det, 5480 * det, 6150 * det],
              [0.010, 0.008, 0.006, 0.005, 0.004], [1.0, 0.8, 0.7, 0.5, 0.35])
    tock = modes(dur, [1150 * det, 1750 * det], [0.004, 0.003], [0.6, 0.35])
    y = excite(f, r + (0.8 - 0.4 * v) * tock)
    y += 0.05 * highpass(rng.standard_normal(len(y)), 3000) * np.exp(-t_axis(dur) / 0.0015)
    return fade_tail(room(y, 0.12))

def cue_strike(p):
    """p: shot power 0..1"""
    width = 0.0012 - 0.0006 * p                       # leather tip: a longer, softer contact
    f = half_sine_pulse(width)
    dur = 0.18
    shaft = modes(dur, [420, 760, 1180, 1690], [0.018, 0.012, 0.008, 0.006], [1.0, 0.7, 0.45, 0.3])
    ball = modes(dur, [2950, 3870, 4720], [0.008, 0.006, 0.005], [0.5, 0.4, 0.3])
    y = excite(f, shaft + (0.3 + 0.9 * p) * ball)
    if p > 0.6:                                       # the crack of a hard break
        y += (p - 0.6) * 2.0 * excite(half_sine_pulse(0.00015), ball) * 1.5
    y += 0.06 * bandpass(rng.standard_normal(len(y)), 800, 5000) * np.exp(-t_axis(dur) / 0.004)
    return fade_tail(room(y, 0.15))

def cushion(v):
    dur = 0.2
    t = t_axis(dur)
    width = 0.004 - 0.0015 * v                        # rubber nose: a few ms of contact
    f = half_sine_pulse(width)
    rail = modes(dur, [96, 143, 228, 310, 415], [0.05, 0.04, 0.03, 0.02, 0.015], [1.0, 0.8, 0.6, 0.4, 0.3])
    y = excite(f, rail)
    y += 0.35 * lowpass(rng.standard_normal(len(t)), 900) * np.exp(-t / 0.006) * (0.5 + v)
    y += (0.25 + 0.5 * v) * excite(half_sine_pulse(0.0003), modes(dur, [2950, 3870], [0.004, 0.003], [0.4, 0.3]))
    return fade_tail(room(y, 0.12))

def pocket(variant):
    dur = 0.75
    t = t_axis(dur)
    y = 0.8 * pad(cushion(0.55), dur)                 # knock on the jaw / pocket entry
    # drop: the ball falls ~10 cm and bounces in the pocket cup/net
    t0, gap, a = 0.085 + 0.01 * variant, 0.11 - 0.015 * variant, 1.0
    cup = [180 + 30 * variant, 330, 620]
    while a > 0.06 and t0 < dur - 0.05:
        k = int(t0 * FS)
        hit = excite(half_sine_pulse(0.0009), modes(0.2, cup, [0.04, 0.025, 0.012], [1.0, 0.6, 0.35]))
        hit += 0.35 * excite(half_sine_pulse(0.0002), modes(0.2, [2950, 3870, 4720], [0.006, 0.005, 0.004], [0.5, 0.4, 0.3]))
        n = min(len(hit), len(y) - k)
        y[k:k + n] += a * hit[:n]
        t0 += gap; gap *= 0.62; a *= 0.55
    y += 0.12 * lowpass(rng.standard_normal(len(t)), 300) * np.exp(-t / 0.15)    # rolling settle
    return fade_tail(room(y, 0.18), 20)

def ball_return():
    dur = 1.1
    t = t_axis(dur)
    env = np.minimum(1, t / 0.12) * np.exp(-np.maximum(0, t - 0.75) / 0.06)
    rot = 0.5 + 0.5 * np.sin(2 * np.pi * (14 + 6 * t) * t)          # ball turning over the channel seams
    y = bandpass(rng.standard_normal(len(t)), 90, 700) * env * (0.6 + 0.4 * rot)
    y += 0.4 * modes(dur, [110, 165], [0.3, 0.2], [1, 0.6]) * env
    k = int(0.84 * FS)                                                 # clack into the waiting balls
    hit = ball_click(0.45)[:len(y) - k]
    y[k:k + len(hit)] += 2.2 * hit
    return fade_tail(room(y, 0.15), 15)

def fm_bell(f0, dur, ratio=3.5, index=2.5, decay=0.5):
    t = t_axis(dur)
    m = index * np.exp(-t / (decay * 0.6)) * np.sin(2 * np.pi * f0 * ratio * t)
    return np.sin(2 * np.pi * f0 * t + m) * np.exp(-t / decay) * np.minimum(1, t / 0.002)

def menu_move():
    y = excite(half_sine_pulse(0.0004), modes(0.06, [1900, 2800, 4100], [0.01, 0.007, 0.004], [1, 0.6, 0.3]))
    return fade_tail(room(y, 0.08))

def menu_change():
    y = pad(menu_move(), 0.12)
    k = int(0.045 * FS)
    y[k:] += 0.8 * pad(excite(half_sine_pulse(0.0004), modes(0.06, [2300, 3300, 4600], [0.01, 0.007, 0.004], [1, 0.6, 0.3])), 0.12)[:len(y) - k]
    return fade_tail(y)

def menu_select():
    y = 0.8 * fm_bell(784, 0.6, 3.5, 2.0, 0.22) + 0.6 * pad(np.zeros(int(0.07 * FS)), 0.6)
    k = int(0.07 * FS)
    y[k:] += fm_bell(1175, 0.6, 3.5, 2.0, 0.28)[:len(y) - k]
    return fade_tail(room(y, 0.2), 30)

def foul_cue():
    """subtle: two soft descending 'woody' tones"""
    dur = 0.55
    y = np.zeros(int(dur * FS))
    for k, (f, a) in enumerate(((311, 1.0), (233, 0.9))):
        s = int(k * 0.17 * FS)
        tt = t_axis(dur)[:len(y) - s]
        tone = (np.sin(2 * np.pi * f * tt) + 0.35 * np.sin(4 * np.pi * f * tt) + 0.12 * np.sin(6 * np.pi * f * tt))
        y[s:] += a * tone * np.exp(-tt / 0.12) * np.minimum(1, tt / 0.004)
    return fade_tail(room(y, 0.2), 30)

def win_jingle():
    """an original rising arpeggio (C major add9) on FM bells over a soft chord"""
    dur = 2.4
    y = np.zeros(int(dur * FS))
    notes = [523.25, 659.25, 783.99, 1046.5, 1174.66, 1318.5]
    for k, f in enumerate(notes):
        s = int(k * 0.11 * FS)
        b = fm_bell(f, dur, 3.5 if k % 2 else 2.0, 1.8, 0.55)[:len(y) - s]
        y[s:] += (0.7 if k < 5 else 1.0) * b
    s = int(0.66 * FS)
    tt = t_axis(dur)[:len(y) - s]
    chord = sum(np.sin(2 * np.pi * f * tt) for f in (261.63, 329.63, 392.0, 587.33))
    y[s:] += 0.22 * chord * np.minimum(1, tt / 0.05) * np.exp(-tt / 0.8)
    return fade_tail(room(y, 0.25), 60)

def main():
    os.makedirs(OUT, exist_ok=True)
    sizes = {}
    # (name, signal, peak level): levels are set by ear-equivalent loudness, quieter impacts quieter
    for i, v in enumerate((0.1, 0.3, 0.5, 0.75, 1.0)):
        sizes['click%d' % i] = write('click%d' % i, ball_click(v), 0.16 + 0.54 * v)
    for i, v in enumerate((0.2, 0.55, 1.0)):
        sizes['cushion%d' % i] = write('cushion%d' % i, cushion(v), 0.22 + 0.45 * v)
    for i, p in enumerate((0.15, 0.55, 1.0)):
        sizes['cue%d' % i] = write('cue%d' % i, cue_strike(p), 0.3 + 0.45 * p)
    sizes['pocket0'] = write('pocket0', pocket(0), 0.7)
    sizes['pocket1'] = write('pocket1', pocket(1), 0.7)
    sizes['ret'] = write('ret', ball_return(), 0.45)
    sizes['menu_move'] = write('menu_move', menu_move(), 0.45)
    sizes['menu_change'] = write('menu_change', menu_change(), 0.5)
    sizes['menu_select'] = write('menu_select', menu_select(), 0.6)
    sizes['foul'] = write('foul', foul_cue(), 0.55)
    sizes['win'] = write('win', win_jingle(), 0.7)
    with open(os.path.join(OUT, 'LICENSES.txt'), 'w') as f:
        f.write('All sound effects in this directory are synthesised from scratch by tools/gen_sfx.py\n'
                '(procedural modal/impact synthesis, filtered noise, FM bells). No recorded or third-party\n'
                'samples are used. They are original work made for Neo-Pool and need no attribution.\n')
    tot = sum(sizes.values())
    print('%d sounds, %d bytes at %d Hz' % (len(sizes), tot, FS_OUT))

if __name__ == '__main__':
    main()
