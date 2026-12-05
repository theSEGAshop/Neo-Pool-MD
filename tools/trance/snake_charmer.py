#!/usr/bin/env python3
"""New trance song (res/music/chip/trance_17.vgm): SNAKE CHARMER.
Exotic Goa-style trance in E Phrygian dominant (E F G# A B C D: the 'snake charmer' scale), F# for the
last minute, 144 BPM, 144 bars = 4:00, 36 bars a minute, 4-bar phrases, every minute ends on E major.
Things no other Neo-Pool song has: the scale; a cross-rhythm koto theme (dotted 8ths, 3+3+3+3+4 a bar) in
chords; a slap bass that jumps root-octave-fifth and leans on the flat second; laser zaps (falling FM pitch
sweeps, each with two ping-pong echoes) in the intro, grooves and mini-breaks, fading in and out and
stepping left to right across each run (the YM2612 pans L, centre or R only). Clean drums: 8th hats, snare on 2 and 4, no fills."""
import os, sys, math
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))   # tools/
from gen_chiptunes import P, CLEAN, song, render, mk, M, SP_144, BS, CH, LD, n

A = 'E F Dm E E F Am E'
B = 'Am Dm F E Am Dm F E'

MA = ('E5.3 G#5.3 B5.3 E5.3 F5.4 | F5.3 A5.3 C6.3 F5.3 E5.4 | D5.3 F5.3 A5.3 D5.3 C5.4 | B4.3 E5.3 G#5.3 B5.3 G#5.4 |'
      'E5.3 G#5.3 B5.3 C6.3 B5.4 | A5.3 C6.3 F5.3 A5.3 G#5.4 | A5.3 E5.3 C5.3 E5.3 F5.4 | G#5.16')
MB = ('C6.6 B5.2 A5.8 | D6.6 C6.2 A5.8 | C6.4 A5.4 F5.4 A5.4 | G#5.8 B5.8 |'
      'A5.6 C6.2 E5.8 | F5.6 A5.2 D5.8 | F5.4 G#5.4 A5.4 C6.4 | B5.8 G#5.8')

KOTO, WLEAD, ZAP, PAD, BASS = 'koto', 'wlead', 'sqlead', 'pad', 'slap'
ZAP_BEND = [1.0, 0.86, 0.74, 0.64, 0.55, 0.47, 0.41, 0.36, 0.31, 0.27]

def slap_bass(t, plan, progs, shift_bar, shift):
    for b0, b1, f in plan:
        if not f.get('xbass'): continue
        for bar in range(b0, b1):
            k = shift if bar >= shift_bar else 0
            r = progs[f['prog']][(bar - b0) % len(progs[f['prog']])].up(k).root
            s = bar * 16
            if (bar + 1) % 36 == 0:
                t.note(BS, s, 12, r, 0.8); continue
            for st, ln, iv, v in ((0, 2, 0, 1.0), (3, 2, 12, 0.85), (6, 1, 0, 0.9), (8, 2, 7, 0.95),
                                  (11, 2, 12, 0.85), (14, 2, 1, 0.8)):
                t.note(BS, s + st, ln, r + iv, 0.7 * v)

PAN_EVENTS = []                                     # (step, 'L' | 'C' | 'R') for the zap channel

def zaps(t, plan, shift_bar, shift):
    """the snake zaps: falling FM sweeps, two a bar, each with two quieter echoes (3 and 6 steps later) that
    ping one place further right; across each zap section they fade in and out and travel left to right"""
    order = ['L', 'C', 'R']
    for b0, b1, f in plan:
        if not f.get('zaps'): continue
        span = (b1 - b0) * 16
        for bar in range(b0, b1):
            k = shift if bar >= shift_bar else 0
            if (bar + 1) % 36 == 0: continue
            for st, nm in ((0, 'E6' if bar % 2 == 0 else 'G#6'), (8, 'B5')):
                x = ((bar - b0) * 16 + st) / span
                vel = 0.45 + 0.55 * math.sin(math.pi * min(1.0, x + 0.06))
                side = min(2, int(x * 3))
                for d, scale, ln in ((0, 1.0, 3), (3, 0.6, 2), (6, 0.35, 2)):
                    step = bar * 16 + st + d
                    PAN_EVENTS.append((step, order[min(2, side + 1)] if d == 3 else order[side] if d == 0 else order[max(0, min(2, side + (1 if side < 2 else -1)))]))
                    t.note(LD, step, ln, n(nm) + k, vel * scale, bend=ZAP_BEND)
        PAN_EVENTS.append((b1 * 16, 'C'))

def install_pan(t):
    """have the VGM writer add the zap channel's pan changes (YM2612 register B4: L, R or both)"""
    import gen_music as GM
    base = GM.Song
    p = GM.PATCH[ZAP]
    lr = {'L': 0x80, 'R': 0x40, 'C': 0xC0}
    class PanSong(base):
        def __init__(self, *a, **k):
            super().__init__(*a, **k)
            for step, side in PAN_EVENTS:
                self.ym(t.frame(step), LD, 0xB4, lr[side] | (p['ams'] << 4) | p['fms'], 2)
    GM.Song = PanSong

def snake_charmer():
    t = song('SNAKE CHARMER', SP_144, 144, {BS: BASS, CH: PAD, LD: KOTO})
    progs = {'A': [mk(x) for x in A.split()], 'B': [mk(x) for x in B.split()]}
    mels = {'A': M(MA), 'B': M(MB)}
    b = P(CLEAN, bass=None, xbass=True, chords='pad', chord_vel=0.55, phrase=4, second=None, open=True,
          arp=([0, 2, 1, 3, 1, 2], 12, 1))
    theme = lambda **k: P(b, stack=True, chords=None, psg_chords=False, lead_vel=0.84, **k)
    intro = P(b, prog='A', kick=False, snare=False, hats='none', xbass=False, bass='hold', crash=False, zaps=True, arp=None)
    groove = P(b, prog='A', zaps=True)
    single = P(b, prog='B', mel='B', second='echo', echo_oct=0, echo_vol=12, lead_vel=0.78, psg_chords=False)
    brk = P(b, prog='A', kick=False, snare=False, xbass=False, bass='hold', crash=False, dropout=True, riser=True, zaps=True)
    breakdown = P(b, prog='B', mel='B', kick=False, snare=False, hats='none', xbass=False, bass='hold', crash=False,
                  second='echo', echo_oct=1, echo_vol=12, lead_vel=0.74, psg_chords=False, arp=([0, 1, 2, 3], 13, 1))
    plan = [(0, 4, intro), (4, 12, groove), (12, 20, single), (20, 24, brk),
            (24, 36, theme(prog='A', mel='A', end_note='G#5')),
            (36, 40, groove), (40, 48, theme(prog='B', mel='B')), (48, 56, theme(prog='A', mel='A')),
            (56, 64, breakdown), (64, 68, P(brk, xbass=True, bass=None, kick=True)),
            (68, 72, theme(prog='A', mel='A', mel_start=4, end_note='G#5')),
            (72, 80, theme(prog='A', mel='A')), (80, 84, groove), (84, 92, theme(prog='B', mel='B')), (92, 96, brk),
            (96, 108, theme(prog='A', mel='A', end_note='G#5')),
            (108, 116, theme(prog='B', mel='B')), (116, 120, groove), (120, 128, theme(prog='A', mel='A')),
            (128, 132, brk), (132, 144, theme(prog='A', mel='A', end_note='G#5'))]
    for b0, b1, f in plan:
        st = f.get('stack')
        lead = (WLEAD if f.get('mel') == 'B' else KOTO) if st else ZAP if f.get('zaps') else KOTO
        t.instrument(LD, b0 * 16, lead)
        t.instrument(CH, b0 * 16, lead if st else PAD)
    render(t, plan, progs, mels, 36, 108, 2)
    slap_bass(t, plan, progs, 108, 2)
    zaps(t, plan, 108, 2)
    install_pan(t)
    return t

if __name__ == '__main__':
    t = snake_charmer()
    size = t.write(sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), '..', '..', 'res', 'music', 'chip', 'trance_17.vgm'))
    print('%s  %d bars  %.3f s  minute marks %s  VGM %d bytes' % (t.title, t.bars, t.frames / 60,
          [round(t.frame(m * 16 * 36) / 60, 3) for m in (1, 2, 3)], size))
