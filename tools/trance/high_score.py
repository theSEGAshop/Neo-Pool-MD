#!/usr/bin/env python3
"""New trance song (res/music/chip/trance_19.vgm): HIGH SCORE.
Arcade trance, G Mixolydian (A Mixolydian for the last minute), 160 BPM, 160 bars = 4:00, 40 bars a minute,
8-bar phrases, every minute ends on G. The signature is the old chiptune chord trick: a PSG voice flicking
through the chord's notes every frame (60 times a second) so they blur into one shimmering chord, played in
off-beat hits (left out of the steel-drum breakdown). No main theme: a walking theme on marimba, then in
chords on 'crystal' (a new instrument for this song) in the drops; grooves where a main theme would be; an
arcade bass (root/octave 8ths with the flat seventh); the steel drum alone in the breakdown.
Clean drums: 8th hats (open off-beats), snare on 2 and 4, no fills. Gentle FM levels."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))   # tools/
from gen_chiptunes import P, CLEAN, song, render, mk, M, BS, CH, LD
from gen_genres import grid

SP_160 = grid(40)
A = 'G F C G G F Am G'
A2 = 'G F Am G'
B = 'Em C F G Em C F G'

MA = ('D5.2 G5.2 B5.4 A5.2 G5.2 D5.4 | C5.2 F5.2 A5.4 G5.2 F5.2 C6.4 | E5.2 G5.2 C6.4 D6.2 C6.2 G5.4 | B5.6 A5.2 G5.6 F5.2 |'
      'D5.2 G5.2 B5.4 D6.2 B5.2 G5.4 | F5.2 A5.2 C6.4 A5.2 F5.2 C5.4 | E5.2 A5.2 C6.4 B5.2 A5.2 E5.4 | G5.16')
MB = ('B5.4 G5.4 E5.4 G5.4 | C6.4 G5.4 E5.4 G5.4 | A5.4 F5.4 C5.4 F5.4 | G5.4 B5.4 D6.8 |'
      'E5.2 G5.2 B5.4 G5.4 E5.4 | E5.2 G5.2 C6.4 G5.4 E5.4 | F5.2 A5.2 C6.4 A5.4 F5.4 | G5.16')

import gen_music as GM
# a new instrument just for this song: a bright, glassy attack (MUL 7 and 5 modulators fading fast) settling
# into a soft two-octave tone - 'crystal'
GM.PATCH['crystal'] = dict(alg=4, fb=2, ams=0, fms=1, ops=[(0, 7, 30, 1, 31, 0, 14, 4, 8, 7), (3, 1, 6, 1, 31, 0, 5, 1, 3, 7),
                                                         (7, 5, 38, 1, 31, 0, 12, 3, 6, 7), (0, 2, 18, 1, 28, 0, 4, 1, 3, 7)])
HERO, MARIMBA, STEEL, PAD, BASS = 'crystal', 'marimba', 'steel', 'strings', 'bass'

def chip_chords(t, plan, progs, shift_bar, shift):
    """PSG 1: the chord flickered a note per frame, in hits on the off-beat 8ths (and the 'and' of 4 held)"""
    for b0, b1, f in plan:
        lvl = f.get('chip')
        if lvl is None: continue
        for bar in range(b0, b1):
            if (bar + 1) % 40 == 0: continue
            k = shift if bar >= shift_bar else 0
            c = progs[f['prog']][(bar - b0) % len(progs[f['prog']])].up(k)
            tones = [x + 12 for x in c.arp[:3]]
            for st, ln in ((2, 2), (6, 2), (10, 2), (13, 3)):
                f0, f1 = t.frame(bar * 16 + st), t.frame(bar * 16 + st + ln)
                for i in range(f1 - f0):
                    t.tone(0, bar * 16 + st, tones[i % 3], [min(15, lvl + i // 3)], frame_off=i)

def arcade_bass(t, plan, progs, shift_bar, shift):
    for b0, b1, f in plan:
        if not f.get('arcade'): continue
        for bar in range(b0, b1):
            k = shift if bar >= shift_bar else 0
            r = progs[f['prog']][(bar - b0) % len(progs[f['prog']])].up(k).root
            s = bar * 16
            if (bar + 1) % 40 == 0: t.note(BS, s, 12, r, 0.78); continue
            for j, iv in enumerate((0, 0, 12, 0, 7, 0, 12, 10)):
                t.note(BS, s + 2 * j, 2, r + iv, 0.7 if j % 2 == 0 else 0.6)

def high_score():
    t = song('HIGH SCORE', SP_160, 160, {BS: BASS, CH: PAD, LD: HERO})
    progs = {k: [mk(x) for x in v.split()] for k, v in (('A', A), ('A2', A2), ('B', B))}
    mels = {'A': M(MA), 'B': M(MB)}
    b = P(CLEAN, bass=None, arcade=True, chords='pad', chord_vel=0.5, phrase=8, second=None, open=True, arp=None,
          psg_chords=True, chip=10)
    theme = lambda **k: P(b, stack=True, chords=None, psg_chords=False, lead_vel=0.8, **k)
    groove = P(b, prog='A', chip=9)
    walk = P(b, prog='B', mel='B', lead_vel=0.78, second='echo', echo_oct=0, echo_vol=12, psg_chords=False)
    brk = P(b, prog='A', kick=False, snare=False, arcade=False, bass='hold', crash=False, dropout=True, riser=True, chip=9)
    breakdown = P(b, prog='B', mel='B', kick=False, snare=False, hats='none', arcade=False, bass='hold', crash=False,
                  second=None, lead_vel=0.74, psg_chords=False, chip=None)
    plan = [(0, 8, P(b, prog='A', kick=False, snare=False, crash=False)), (8, 16, groove), (16, 24, walk),
            (24, 32, P(groove, prog='A')), (32, 36, groove),
            (36, 40, P(groove, prog='A2', end_note='B5')),
            (40, 48, theme(prog='B', mel='B')), (48, 52, groove), (52, 60, P(groove, prog='A')),
            (60, 72, breakdown), (72, 76, brk), (76, 80, P(groove, prog='A2', end_note='B5')),
            (80, 88, P(groove, prog='A')), (88, 96, theme(prog='B', mel='B')), (96, 100, groove), (100, 104, brk),
            (104, 112, P(groove, prog='A')), (112, 116, groove),
            (116, 120, P(groove, prog='A2', end_note='B5')),
            (120, 128, theme(prog='B', mel='B')), (128, 136, P(groove, prog='A')), (136, 140, groove),
            (140, 144, brk), (144, 152, theme(prog='B', mel='B')), (152, 156, groove),
            (156, 160, P(groove, prog='A2', end_note='B5'))]
    for b0, b1, f in plan:
        st = f.get('stack')
        lead = HERO if st else STEEL if f is breakdown else MARIMBA
        t.instrument(LD, b0 * 16, lead)
        t.instrument(CH, b0 * 16, lead if st else PAD)
    render(t, plan, progs, mels, 40, 120, 2)
    arcade_bass(t, plan, progs, 120, 2)
    chip_chords(t, plan, progs, 120, 2)
    return t

if __name__ == '__main__':
    t = high_score()
    size = t.write(sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), '..', '..', 'res', 'music', 'chip', 'trance_19.vgm'))
    print('%s  %d bars  %.3f s  minute marks %s  VGM %d bytes' % (t.title, t.bars, t.frames / 60,
          [round(t.frame(m * 16 * 40) / 60, 3) for m in (1, 2, 3)], size))
