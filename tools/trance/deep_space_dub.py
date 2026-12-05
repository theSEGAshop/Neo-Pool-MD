#!/usr/bin/env python3
"""New trance song (res/music/chip/trance_18.vgm): DEEP SPACE DUB.
Space-dub trance, B Dorian (C# Dorian for the last minute), 112 BPM, 112 bars = 4:00, 28 bars a minute,
4-bar phrases, every minute ends on Bm. Laid-back themes full of space, played as chords on a 'talking'
lead (each note's tone opens and closes: a wah, written frame by frame); dub organ chords on the off-beats
with ping-pong echoes (left, right, left, fading); bubbles (fast rising PSG blips). A deep, roomy bassline.
Clean drums: 8th hats, snare on 2 and 4, no fills. Gentle FM levels (nothing driven into distortion).
Nothing from other songs."""
import os, sys, random
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))   # tools/
from gen_chiptunes import P, CLEAN, song, render, mk, M, SP_112, BS, CH, LD
import gen_music as GM

A = 'Bm E Bm A G A E Bm'
A2 = 'G A E Bm'
B = 'G A F#m Bm G A E Bm'
MA = ('r.2 F#5.4 D5.2 r.2 B4.6 | r.2 G#5.4 E5.2 r.2 C#5.6 | r.2 A5.2 F#5.2 D5.2 E5.4 F#5.4 | E5.8 C#5.4 A4.4 |'
      'r.2 B5.4 G5.2 r.2 D5.6 | r.2 C#6.4 A5.2 r.2 E5.6 | G#5.4 F#5.4 E5.4 C#5.4 | B5.16')
MB = ('D6.8 B5.8 | C#6.8 A5.8 | A5.4 F#5.4 C#6.8 | B5.16 | G5.4 B5.4 D6.8 | E6.8 C#6.8 | G#5.8 B5.8 | F#5.16')

TALK, ORGAN, VIBE, PAD, BASS = 'lead', 'organ', 'vibe', 'pad', 'bass'
PAN, TLS = [], []                     # (step, channel, side) pan changes; (frame, channel, op, TL) wah writes
LR = {'L': 0x80, 'R': 0x40, 'C': 0xC0}

def dub_bass(t, plan, progs, shift_bar, shift):
    for b0, b1, f in plan:
        if not f.get('dub'): continue
        for bar in range(b0, b1):
            k = shift if bar >= shift_bar else 0
            r = progs[f['prog']][(bar - b0) % len(progs[f['prog']])].up(k).root
            s = bar * 16
            if (bar + 1) % 28 == 0: t.note(BS, s, 12, r, 0.8); continue
            for st, ln, iv, v in ((0, 5, 0, 1.0), (6, 2, 0, 0.8), (8, 3, 7, 0.9), (12, 2, 10, 0.8), (14, 2, 12, 0.85)):
                t.note(BS, s + st, ln, r + iv, 0.72 * v)

def organ_echo(t, plan, progs, shift_bar, shift):
    """dub organ chord on the off-beats (steps 4 and 12), echoed a dotted 8th later three times, ping-pong"""
    for b0, b1, f in plan:
        if not f.get('organ'): continue
        for bar in range(b0, b1):
            k = shift if bar >= shift_bar else 0
            c = progs[f['prog']][(bar - b0) % len(progs[f['prog']])].up(k)
            if (bar + 1) % 28 == 0: continue
            for st in (4, 12):
                for d, v, side in ((0, 0.7, 'C'), (3, 0.45, 'L'), (6, 0.3, 'R'), (9, 0.2, 'L')):
                    if st + d >= 16 and bar + 1 == b1: break
                    t.note(CH, bar * 16 + st + d, 2, c.fm, v)
                    PAN.append((bar * 16 + st + d, CH, side))
        PAN.append((b1 * 16, CH, 'C'))

def bubbles(t, plan, seed=3):
    rng = random.Random(seed)
    for b0, b1, f in plan:
        dens = f.get('bubbles')
        if not dens: continue
        for bar in range(b0, b1):
            if (bar + 1) % 28 == 0: continue
            for st in range(0, 16, 2):
                if t.frame(bar * 16 + st) >= 600: return     # bubbles only in the first 10 seconds
                if rng.random() < dens:
                    base = rng.choice([71, 74, 76, 78, 81])            # B4 .. A5
                    for j, iv in enumerate((0, 2, 5, 7, 10, 12, 15)):
                        v = 10 + j // 2
                        t.tone(0, bar * 16 + st, base + iv, [v, v + 2, 15], frame_off=j)

def wah_notes(t, plan):
    """the talking lead: for every lead note in a 'talk' section, its modulator level sweeps dark -> bright ->
    dark over the note (a vowel-like 'yoi'), written each frame"""
    secs = [(b0 * 16, b1 * 16) for b0, b1, f in plan if f.get('talk')]
    for nt in t.fm[LD]:
        if not any(a <= nt['step'] < z for a, z in secs): continue
        f0, f1 = t.frame(nt['step']), t.frame(nt['step'] + nt['len'])
        fr = max(2, f1 - f0)
        for i in range(1, fr):
            x = i / fr
            tl = int(round(42 - 22 * (x / 0.35 if x < 0.35 else max(0.0, 1 - (x - 0.35) / 0.65))))
            TLS.append((f0 + i, LD, 0, tl))

def install(t):
    base = GM.Song
    class FxSong(base):
        def __init__(self, *a, **k):
            super().__init__(*a, **k)
            for step, ch, side in PAN:
                p = GM.PATCH[ORGAN]
                self.ym(t.frame(step), ch, 0xB4, LR[side] | (p['ams'] << 4) | p['fms'], 2)
            for fr, ch, op, tl in TLS:
                self.ym(fr, ch, 0x40 + (0, 8, 4, 12)[op], tl, 6)
    GM.Song = FxSong

def deep_space_dub():
    t = song('DEEP SPACE DUB', SP_112, 112, {BS: BASS, CH: ORGAN, LD: TALK})
    progs = {k: [mk(x) for x in v.split()] for k, v in (('A', A), ('A2', A2), ('B', B))}
    mels = {'A': M(MA), 'B': M(MB)}
    b = P(CLEAN, bass=None, dub=True, chords=None, phrase=4, second=None, open=True, arp=None, psg_chords=True, psg_vol=13)
    theme = lambda **k: P(b, stack=True, psg_chords=False, lead_vel=0.78, talk=True, bubbles=0.12, **k)
    groove = P(b, prog='A', organ=True, bubbles=0.3)
    space = P(b, prog='A', kick=False, snare=False, hats='none', dub=False, bass='hold', crash=False, bubbles=0.5)
    breakdown = P(b, prog='A', mel='A', kick=False, snare=False, hats='none', dub=False, bass='hold', crash=False,
                  second='echo', echo_oct=1, echo_vol=12, lead_vel=0.72, psg_chords=False, bubbles=0.35, chords='pad', chord_vel=0.45)
    brk = P(b, prog='A', kick=False, snare=False, dub=False, bass='hold', crash=False, organ=True, dropout=True,
            riser=True, bubbles=0.4)
    plan = [(0, 4, space), (4, 8, P(space, organ=True)), (8, 12, P(groove, snare=False, crash=False)),
            (12, 20, theme(prog='A', mel='A')), (20, 24, groove),
            (24, 28, theme(prog='B', mel='B', end_note='F#5')),
            (28, 36, theme(prog='B', mel='B')), (36, 40, groove), (40, 48, breakdown), (48, 52, brk),
            (52, 56, theme(prog='A2', mel='A', mel_start=4, end_note='F#5')),
            (56, 64, theme(prog='A', mel='A')), (64, 68, groove), (68, 76, theme(prog='B', mel='B')), (76, 80, brk),
            (80, 84, theme(prog='A2', mel='A', mel_start=4, end_note='F#5')),
            (84, 92, theme(prog='B', mel='B')), (92, 96, groove), (96, 104, theme(prog='A', mel='A')),
            (104, 108, groove), (108, 112, theme(prog='A2', mel='A', mel_start=4, end_note='F#5'))]
    for b0, b1, f in plan:
        st = f.get('stack')
        t.instrument(LD, b0 * 16, TALK if st else VIBE)
        t.instrument(CH, b0 * 16, TALK if st else ORGAN)
    render(t, plan, progs, mels, 28, 84, 2)
    dub_bass(t, plan, progs, 84, 2)
    organ_echo(t, plan, progs, 84, 2)
    bubbles(t, plan)
    wah_notes(t, plan)
    install(t)
    return t

if __name__ == '__main__':
    t = deep_space_dub()
    size = t.write(sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), '..', '..', 'res', 'music', 'chip', 'trance_18.vgm'))
    print('%s  %d bars  %.3f s  minute marks %s  VGM %d bytes' % (t.title, t.bars, t.frames / 60,
          [round(t.frame(m * 16 * 28) / 60, 3) for m in (1, 2, 3)], size))
