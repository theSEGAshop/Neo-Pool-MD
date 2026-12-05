#!/usr/bin/env python3
"""New trance song (res/music/chip/trance_16.vgm): PEARLY GATES.
Euphoric, spaced-out trance, Db major (Eb major for the last minute), 128 BPM, 128 bars = 4:00, 32 bars a
minute, 8-bar phrases, every minute ends on Db. Long soaring themes (whole and half notes) played as chords,
a heavenly no-kick intro, and twinkles everywhere: random high PSG sparkles from the chord's notes, plus a
falling cascade of twinkles into each new section. Clean drums: 8th hats, snare on 2 and 4, no fills.
Written from scratch: no riff, progression or rhythm from any other Neo-Pool song."""
import os, sys, random
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))   # tools/
from gen_chiptunes import P, CLEAN, song, render, mk, M, SP_128, BS, CH, LD

A = 'Gb Ab Fm Bbm Gb Ab Db Db'        # IV V iii vi IV V I I
B = 'Bbm Gb Db Ab Bbm Gb Ab Db'       # vi IV I V vi IV V I
U = 'Gb Ab Ab'                        # the lift into the second minute
H = 'Db'

MA = ('Bb5.8 Ab5.4 Gb5.4 | Ab5.12 Eb5.4 | F5.8 Ab5.4 C6.4 | Db6.12 C6.2 Bb5.2 |'
      'Bb5.6 Db6.6 Bb5.4 | C6.8 Ab5.4 Eb5.4 | F5.8 Ab5.8 | Db6.16')
MB = ('Db6.4 C6.4 Bb5.8 | Bb5.4 Ab5.4 Gb5.8 | F5.4 Ab5.4 Db6.8 | C6.16 |'
      'Db6.4 C6.4 Bb5.4 F5.4 | Gb5.8 Bb5.8 | Ab5.8 C6.8 | Db6.16')

LEAD, LEAD2, BELL, PAD, BASS = 'saw', 'strings', 'celesta', 'dpad', 'sub'

def sparkles(t, plan, progs, shift_bar, shift, seed=7):
    """twinkles on PSG 1 wherever a section asks for them: random chord notes two octaves up, each a short
    fading ping; on a section's last half-bar, a falling cascade down the chord"""
    rng = random.Random(seed)
    for b0, b1, f in plan:
        dens = f.get('sparkle')
        if not dens: continue
        for bar in range(b0, b1):
            k = shift if bar >= shift_bar else 0
            c = progs[f['prog']][(bar - b0) % len(progs[f['prog']])].up(k)
            tones = sorted(x + 24 for x in c.arp)
            s = bar * 16
            last = bar + 1 == b1 and (bar + 1) % 32 != 0
            for st in range(16):
                if last and st >= 8:
                    note = tones[::-1][(st - 8) % len(tones)] + (12 if st < 12 else 0)
                    t.tone(0, s + st, note, [8, 8, 9, 10, 11, 12, 13, 14, 15])
                elif (bar + 1) % 32 == 0 and st >= 8:
                    break                                  # the minute's held chord stays clean
                elif rng.random() < dens:
                    vol = rng.choice([9, 10, 11])
                    t.tone(0, s + st, rng.choice(tones), [vol, vol, vol + 1, vol + 1, vol + 2, vol + 2, vol + 3, vol + 4, vol + 5, vol + 6, 15])

def pearly_gates():
    t = song('PEARLY GATES', SP_128, 128, {BS: BASS, CH: PAD, LD: BELL})
    progs = {k: [mk(x) for x in v.split()] for k, v in (('A', A), ('B', B), ('U', U), ('H', H))}
    mels = {'A': M(MA), 'B': M(MB)}
    b = P(CLEAN, bass='sync', chords='pad', chord_vel=0.55, phrase=8, second=None, open=True, arp=None)
    theme = lambda **k: P(b, bass='eighths', stack=True, chords=None, psg_chords=False, lead_vel=0.84, sparkle=0.35, **k)
    heaven = P(b, prog='A', kick=False, snare=False, hats='none', bass='hold', crash=False, sparkle=0.45)
    bell = P(b, prog='B', mel='B', kick=False, snare=False, bass='hold', crash=False, lead_vel=0.7,
             second='echo', echo_oct=0, echo_vol=12, sparkle=0.3, psg_chords=False)
    groove = P(b, prog='A', sparkle=0.5)
    brk = P(b, prog='A', kick=False, snare=False, bass='hold', crash=False, dropout=True, riser=True, sparkle=0.55)
    breakdown = P(b, prog='A', mel='A', kick=False, snare=False, hats='none', bass='hold', crash=False,
                  lead_vel=0.72, second='echo', echo_oct=0, echo_vol=12, psg_chords=False, sparkle=0.5)
    lift = P(b, prog='U', bass='eighths', dropout=True, riser=True, sparkle=0.4)
    held = P(b, prog='H', end_note='Db6')
    plan = [(0, 8, heaven), (8, 16, bell), (16, 24, groove), (24, 32, theme(prog='A', mel='A', end_note='Db6')),
            (32, 40, groove), (40, 48, theme(prog='B', mel='B')), (48, 60, breakdown), (60, 63, lift), (63, 64, held),
            (64, 80, theme(prog='A', mel='A')), (80, 84, groove), (84, 88, brk),
            (88, 96, theme(prog='B', mel='B', end_note='Db6')),
            (96, 104, theme(prog='A', mel='A')), (104, 108, groove), (108, 116, theme(prog='B', mel='B')),
            (116, 120, brk), (120, 128, theme(prog='A', mel='A', end_note='Db6'))]
    for b0, b1, f in plan:
        st = f.get('stack')
        lead = (LEAD2 if f.get('mel') == 'B' else LEAD) if st else BELL
        t.instrument(LD, b0 * 16, lead)
        t.instrument(CH, b0 * 16, lead if st else PAD)
    render(t, plan, progs, mels, 32, 96, 2)
    sparkles(t, plan, progs, 96, 2)
    return t

if __name__ == '__main__':
    t = pearly_gates()
    size = t.write(sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), '..', '..', 'res', 'music', 'chip', 'trance_16.vgm'))
    print('%s  %d bars  %.3f s  minute marks %s  VGM %d bytes' % (t.title, t.bars, t.frames / 60,
          [round(t.frame(m * 16 * 32) / 60, 3) for m in (1, 2, 3)], size))
