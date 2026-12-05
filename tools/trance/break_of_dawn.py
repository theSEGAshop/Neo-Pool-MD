#!/usr/bin/env python3
"""New trance song (res/music/chip/trance_14.vgm): BREAK OF DAWN.
Uplifting trance, E major (F# major for the last minute), 128 BPM, 128 bars = 4:00, 32 bars a minute,
8-bar phrases, every minute ends on the tonic. Nothing from Baize Runner: a major key, long anthemic notes
(no stutter, no running 8ths), offbeat 'pulse' bass and octave bass (no rolling bass), held pads (no
gated chords), a pluck counter-melody, a piano breakdown (no choir). Clean drums: 8th hats, snare 2 and 4."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))   # tools/
from gen_chiptunes import P, CLEAN, song, render, mk, M, SP_128, BS, CH, LD

A = 'A E B C#m A E B E'           # IV I V vi IV I V I
C = 'C#m G#m A B C#m A B E'       # vi iii IV V vi IV V I

MA = ('C#6.6 B5.6 A5.4 | G#5.6 B5.6 E6.4 | F#6.6 E6.4 D#6.2 B5.4 | E6.12 r.2 B5.2 |'
      'C#6.6 E6.6 A6.4 | G#6.6 F#6.4 E6.2 B5.4 | D#6.4 F#6.4 B6.6 A6.2 | G#6.16')
MB = ('E5.2 A5.2 C#6.4 E5.2 A5.2 B5.4 | E5.2 G#5.2 B5.4 E5.2 G#5.2 E6.4 |'
      'F#5.2 B5.2 D#6.4 F#5.2 B5.2 C#6.4 | E5.2 G#5.2 C#6.8 r.4 |'
      'E5.2 A5.2 E6.4 C#6.2 B5.2 A5.4 | G#5.2 B5.2 E6.4 D#6.2 B5.2 G#5.4 |'
      'F#5.2 B5.2 D#6.4 F#6.2 E6.2 D#6.4 | E6.16')
MC = ('r.2 E6.4 C#6.4 G#5.6 | r.2 D#6.4 B5.4 G#5.6 | r.2 E6.4 C#6.4 A5.2 C#6.4 | D#6.8 F#6.8 |'
      'r.2 G#6.4 E6.4 C#6.6 | r.2 A6.4 E6.4 C#6.6 | B6.4 A6.4 G#6.4 F#6.4 | E6.16')

LEAD, PLUCK, PIANO, PAD, BASS = 'pumpsyn', 'tpluck', 'piano', 'strings', 'sub'

def break_of_dawn():
    t = song('BREAK OF DAWN', SP_128, 128, {BS: BASS, CH: PAD, LD: LEAD})
    progs = {'A': [mk(x) for x in A.split()], 'C': [mk(x) for x in C.split()]}
    mels = {'A': M(MA), 'B': M(MB), 'C': M(MC)}
    b = P(CLEAN, bass='pulse', chords='pad', chord_vel=0.58, phrase=8, second=None, open=True)
    arp8 = dict(arp=([0, 1, 2, 3, 2, 1, 2, 3], 12, 1), arp_rate=2)
    drop = lambda **k: P(b, bass='oct', arp=([0, 2, 1, 3], 12, 1), stack=True, chords=None, psg_chords=False,
                         lead_vel=0.82, **k)
    pluck = lambda **k: P(b, prog='A', mel='B', lead_vel=0.78, second='echo', echo_oct=0, echo_vol=12, **k)
    intro = P(b, prog='A', crash=False, **arp8)
    build = P(b, prog='A', arp=([0, 1, 2, 3], 12, 1), dropout=True, riser=True)
    breakdown = P(b, prog='A', mel='A', kick=False, snare=False, hats='none', bass='hold', crash=False,
                  second='echo', echo_oct=1, lead_vel=0.75, chord_vel=0.5, **arp8)
    plan = [(0, 8, intro), (8, 16, pluck(**arp8)), (16, 24, build),
            (24, 32, drop(prog='A', mel='A', end_note='G#6')),
            (32, 48, breakdown), (48, 56, build), (56, 64, drop(prog='A', mel='A', end_note='G#6')),
            (64, 72, pluck(bass='oct', arp=([0, 2, 1, 3], 12, 1))), (72, 80, drop(prog='C', mel='C')),
            (80, 88, drop(prog='A', mel='A')), (88, 96, drop(prog='C', mel='C', end_note='E6')),
            (96, 104, drop(prog='A', mel='A')), (104, 112, drop(prog='C', mel='C')),
            (112, 120, drop(prog='A', mel='A')), (120, 128, drop(prog='A', mel='A', end_note='G#6'))]
    for b0, b1, f in plan:
        st = f.get('stack')
        t.instrument(LD, b0 * 16, LEAD if st else PIANO if f is breakdown else PLUCK)
        t.instrument(CH, b0 * 16, LEAD if st else PAD)
    render(t, plan, progs, mels, 32, 96, 2)
    return t

if __name__ == '__main__':
    t = break_of_dawn()
    size = t.write(sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), '..', '..', 'res', 'music', 'chip', 'trance_14.vgm'))
    print('%s  %d bars  %.3f s  minute marks %s  VGM %d bytes' % (t.title, t.bars, t.frames / 60,
          [round(t.frame(m * 16 * 32) / 60, 3) for m in (1, 2, 3)], size))
