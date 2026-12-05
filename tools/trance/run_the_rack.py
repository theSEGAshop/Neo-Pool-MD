#!/usr/bin/env python3
"""New trance song (res/music/chip/trance_15.vgm): RUN THE RACK.
Two-riff anthem trance, A minor (B minor for the last minute), 128 BPM, 128 bars = 4:00, 32 bars a minute,
8-bar phrases, every minute ends on Am. Two hooks in chords that take turns every 8 bars: a bouncy 3-3-2
hook on a supersaw and a rising-arpeggio riff on brass, both low (A4-A5). 4-bar grooves (no lead) and
mini-breaks (kick out, a riser back in) between the riffs, a rising build theme that lands on E major, a vox
breakdown. Galloping bass, electro bass in the drops, open off-beat hats. Clean drums: 8th hats, snare on 2
and 4, no fills."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))   # tools/
from gen_chiptunes import P, CLEAN, song, render, mk, M, SP_128, BS, CH, LD

A = 'Am F C G Am F G Am'
B = 'F G Em Am F G E E'
K = 'Am F G Am'            # a 4-bar turnaround back to Am, for the first minute's end

MA = ('A4.2 C5.2 E5.3 D5.3 C5.2 E5.4 | F5.3 E5.3 C5.2 A4.4 C5.4 | G4.2 C5.2 E5.3 D5.3 C5.2 E5.4 | D5.3 B4.3 G4.2 D5.8 |'
      'A4.2 C5.2 E5.3 D5.3 C5.2 E5.4 | F5.3 E5.3 C5.2 A5.4 G5.4 | G5.3 F5.3 D5.2 B4.4 D5.4 | A5.6 E5.2 A4.8')
MB = ('A4.4 C5.4 F5.4 E5.4 | D5.4 B4.4 G4.4 B4.4 | G4.4 B4.4 E5.4 D5.4 | C5.8 E5.8 |'
      'A4.4 C5.4 F5.4 A5.4 | G5.4 D5.4 B4.4 D5.4 | E5.4 G#5.4 B5.4 G#5.4 | E5.16')
MD = ('C5.4 A4.2 C5.2 E5.2 A5.2 G5.4 | F5.4 C5.2 F5.2 A5.2 G5.2 F5.4 | E5.4 C5.2 E5.2 G5.2 C6.2 B5.4 | D5.4 B4.2 D5.2 G5.8 |'
      'C5.4 A4.2 C5.2 E5.2 A5.2 G5.4 | F5.4 A5.2 C6.2 A5.2 F5.2 C5.4 | B4.4 D5.2 G5.2 B5.2 A5.2 G5.4 | A5.8 E5.4 A4.4')
LEAD2 = 'brass'

LEAD, SINGLE, VOX, PAD, BASS = 'ssaw', 'sqlead', 'vox', 'trpad', 'bass'

def run_the_rack():
    t = song('RUN THE RACK', SP_128, 128, {BS: BASS, CH: PAD, LD: LEAD})
    progs = {k: [mk(x) for x in v.split()] for k, v in (('A', A), ('B', B), ('K', K))}
    mels = {'A': M(MA), 'B': M(MB), 'D': M(MD)}
    b = P(CLEAN, bass='gallop', chords='pad', chord_vel=0.58, phrase=8, second=None, open=True)
    arp = ([0, 1, 2, 3, 2, 1], 12, 1)
    drop = lambda **k: P(b, bass='electro', arp=arp, stack=True, chords=None, psg_chords=False, lead_vel=0.85, **k)
    single = P(b, prog='B', mel='B', lead_vel=0.8, second='echo', echo_oct=1, arp=([0, 2, 1, 3], 13, 0))
    build = P(b, prog='A', arp=([0, 1, 2, 3], 12, 1), dropout=True, riser=True)
    held = P(b, prog='A', end_note='E5')
    breakdown = P(b, prog='A', mel='A', kick=False, snare=False, hats='none', bass='hold', crash=False,
                  second='echo', echo_oct=1, lead_vel=0.75, chord_vel=0.5, arp=([0, 1, 2, 3], 13, 1), arp_rate=2)
    groove = P(b, prog='A', arp=([0, 1, 2, 3, 2, 1], 12, 1))                    # no lead: a breather
    brk = P(b, prog='A', kick=False, snare=False, bass='hold', arp=([0, 2, 1, 3], 12, 1), crash=False,
            dropout=True, riser=True)                                           # kick out, riser back in
    turn = P(b, prog='K', arp=([0, 1, 2, 3, 2, 1], 12, 1), end_note='A5')
    plan = [(0, 8, P(b, prog='A', crash=False, arp=([0, 1, 2, 1], 13, 0))), (8, 16, single), (16, 20, build),
            (20, 28, drop(prog='A', mel='A')), (28, 32, turn),
            (32, 40, drop(prog='A', mel='D')), (40, 44, brk), (44, 52, drop(prog='A', mel='A')),
            (52, 60, breakdown), (60, 63, build), (63, 64, held),
            (64, 72, drop(prog='A', mel='D')), (72, 76, groove), (76, 84, drop(prog='A', mel='A')),
            (84, 88, brk), (88, 96, drop(prog='A', mel='D', end_note='A5')),
            (96, 104, drop(prog='A', mel='A')), (104, 108, groove), (108, 116, drop(prog='A', mel='D')),
            (116, 120, brk), (120, 128, drop(prog='A', mel='A', end_note='A5'))]
    for b0, b1, f in plan:
        st = f.get('stack')
        if st and f.get('mel') == 'D': st = LEAD2
        elif st: st = LEAD
        t.instrument(LD, b0 * 16, st if st else VOX if f is breakdown else SINGLE)
        t.instrument(CH, b0 * 16, st if st else PAD)
    render(t, plan, progs, mels, 32, 96, 2)
    return t

if __name__ == '__main__':
    t = run_the_rack()
    size = t.write(sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), '..', '..', 'res', 'music', 'chip', 'trance_15.vgm'))
    print('%s  %d bars  %.3f s  minute marks %s  VGM %d bytes' % (t.title, t.bars, t.frames / 60,
          [round(t.frame(m * 16 * 32) / 60, 3) for m in (1, 2, 3)], size))
