#!/usr/bin/env python3
"""New trance song (res/music/chip/trance_20.vgm): LAST ORDERS.
Balearic progressive trance, B minor (C# minor for the last minute), 144 BPM, 144 bars = 4:00, 36 bars a
minute, 4-bar phrases, every minute ends on Bm. Strummed chords (the three PSG voices starting a couple of
frames apart, like a guitar, in a down-up pattern), a syncopated verse tune of its own, and a chorus that
opens with the first four bars of the title theme (Green Baize Dreams) on bells, then answers with its own
phrase. The chorus comes three times in the song, so the quote stays a treat. Deep bass, clean drums:
8th hats (open off-beats), snare on 2 and 4, no fills."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))   # tools/
from gen_chiptunes import P, CLEAN, song, render, mk, M, SP_144, BS, CH, LD

V = 'Bm F#m G D Bm F#m Em F#'          # the verse: ends on F# major, leading into what follows
C = 'Bm Bm G G D A Em Bm'              # the chorus: the title theme's own chords under its first four bars
C2 = 'D A Em Bm'                       # the chorus's answer on its own (a minute's end)
G = 'Bm G D A'                         # grooves

MV = ('r.2 D5.3 F#5.3 B5.2 A5.2 F#5.4 | r.2 C#5.3 F#5.3 A5.2 F#5.2 C#5.4 | r.2 D5.3 G5.3 B5.2 A5.2 G5.4 | F#5.6 E5.2 D5.8 |'
      'r.2 D5.3 F#5.3 B5.2 C#6.2 D6.4 | C#6.3 A5.3 F#5.2 A5.4 C#6.4 | B5.3 G5.3 E5.2 G5.4 B5.4 | A#5.8 C#6.4 A#5.4')
MC = ('F#5.8 E5.4 D5.4 | D5.6 E5.2 F#5.8 | G5.8 F#5.4 E5.4 | D5.12 B4.4 |'      # Green Baize Dreams, bars 1-4
      'A5.4 F#5.4 D5.8 | E5.4 C#5.4 A4.8 | G5.6 F#5.2 E5.8 | F#5.16')           # the answer

VERSE, BELLS, FLUTE, PAD, BASS = 'pluck', 'gbell', 'flute', 'trpad', 'sub'
STRUM = [(0, 3), (3, 1), (6, 2), (8, 2), (10, 2), (12, 2), (14, 2)]      # down, up, down, up, down, down, up

def strums(t, plan, progs, shift_bar, shift):
    """the strummed chord on PSG 1-3: low to high, 2 frames apart (down-strokes) or high to low (up)"""
    for b0, b1, f in plan:
        lvl = f.get('strum')
        if lvl is None: continue
        for bar in range(b0, b1):
            if (bar + 1) % 36 == 0: continue
            k = shift if bar >= shift_bar else 0
            c = progs[f['prog']][(bar - b0) % len(progs[f['prog']])].up(k)
            notes = sorted(x - 12 for x in c.arp[:3])
            for j, (st, ln) in enumerate(STRUM):
                fr = t.frame(bar * 16 + st + ln) - t.frame(bar * 16 + st)
                up = j in (1, 3, 6)
                v0 = lvl + (1 if up else 0)
                for i, nt in enumerate(notes[::-1] if up else notes):
                    off = 2 * i
                    vols = [min(15, v0 + d // 3) for d in range(max(1, fr - off))]
                    t.tone(i, bar * 16 + st, nt, vols, frame_off=off)

def last_orders():
    t = song('LAST ORDERS', SP_144, 144, {BS: BASS, CH: PAD, LD: VERSE})
    progs = {k: [mk(x) for x in v.split()] for k, v in (('V', V), ('C', C), ('C2', C2), ('G', G))}
    mels = {'V': M(MV), 'C': M(MC)}
    b = P(CLEAN, bass='deep', chords='pad', chord_vel=0.5, phrase=4, second=None, open=True, arp=None,
          psg_chords=False, strum=11)
    stack = lambda **k: P(b, stack=True, chords=None, strum=None, lead_vel=0.8, **k)
    groove = P(b, prog='G')
    verse1 = P(b, prog='V', mel='V', lead_vel=0.8)
    brk = P(b, prog='G', kick=False, snare=False, bass='hold', crash=False, dropout=True, riser=True)
    breakdown = P(b, prog='V', mel='V', kick=False, snare=False, hats='none', bass='hold', crash=False, lead_vel=0.74,
                  strum=12)
    chorus = lambda **k: stack(prog='C', mel='C', **k)
    answer = stack(prog='C2', mel='C', mel_start=4, end_note='F#5')
    plan = [(0, 4, P(b, prog='G', kick=False, snare=False, hats='none', bass='hold', crash=False)),
            (4, 12, groove), (12, 20, verse1), (20, 24, groove), (24, 28, brk), (28, 36, chorus(end_note='F#5')),
            (36, 44, stack(prog='V', mel='V')), (44, 48, groove), (48, 60, breakdown), (60, 64, brk),
            (64, 72, chorus(end_note='F#5')),
            (72, 80, stack(prog='V', mel='V')), (80, 84, groove), (84, 88, brk), (88, 96, verse1), (96, 104, groove),
            (104, 108, answer),
            (108, 116, stack(prog='V', mel='V')), (116, 120, groove), (120, 124, brk), (124, 132, chorus()),
            (132, 140, stack(prog='V', mel='V')), (140, 144, answer)]
    for b0, b1, f in plan:
        st = f.get('stack')
        lead = (BELLS if f.get('prog') in ('C', 'C2') else VERSE) if st else FLUTE if f is breakdown else VERSE
        t.instrument(LD, b0 * 16, lead)
        t.instrument(CH, b0 * 16, lead if st else PAD)
    render(t, plan, progs, mels, 36, 108, 2)
    strums(t, plan, progs, 108, 2)
    return t

if __name__ == '__main__':
    t = last_orders()
    size = t.write(sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), '..', '..', 'res', 'music', 'chip', 'trance_20.vgm'))
    print('%s  %d bars  %.3f s  minute marks %s  VGM %d bytes' % (t.title, t.bars, t.frames / 60,
          [round(t.frame(m * 16 * 36) / 60, 3) for m in (1, 2, 3)], size))
