#!/usr/bin/env python3
"""Checks for generated songs: 4:00 long, minute marks on bar lines with a held cadence bar before each,
clean drums (snare only on 2 and 4, no doubled hits, at most 8 noise hits a bar) and lead notes in range.
    python3 tools/check_songs.py pop lounge ...
"""
import os, sys
from collections import Counter
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import gen_genres as GG
import gen_chiptunes as G

def check(t, B):
    bad = []
    if t.frames != 14400: bad.append('length %d frames' % t.frames)
    for m in (1, 2, 3):
        if t.frame(m * B * 16) != 3600 * m: bad.append('minute %d at frame %d' % (m, t.frame(m * B * 16)))
    att = t.att[3]; bf = [t.frame(b * 16) for b in range(t.bars + 1)]
    hits = [f for f in range(1, t.frames) if att[f] < att[f - 1] - 1]; pb = Counter(); b = 0
    for f in hits:
        while b + 1 < len(bf) and f >= bf[b + 1]: b += 1
        pb[b] += 1
    if max(pb.values()) > 8: bad.append('%d noise hits in a bar' % max(pb.values()))
    odd = [x for x in t.fm[1] if (x['step'] % 16) not in (4, 12) or x['fo']]
    if odd: bad.append('%d snares off 2 and 4' % len(odd))
    for m in (1, 2, 3, 4):                                   # the bar before each minute mark ends quietly
        last = m * B - 1
        late = [x for x in t.fm[0] if last * 16 + 9 <= x['step'] < (last + 1) * 16]
        if late: bad.append('kick in the second half of cadence bar %d' % last)
    lo = min(x['note'] for x in t.fm[4]); hi = max(x['note'] for x in t.fm[4])
    if hi > G.n('D7') or lo < G.n('F4'): bad.append('lead %s-%s' % (G._nm(lo), G._nm(hi)))
    return bad, (G._nm(lo), G._nm(hi))

if __name__ == '__main__':
    ok = True
    for g in sys.argv[1:]:
        for fname, title, seed, key, deck in GG.songs_for(g, GG.COUNT[g]):
            t = GG.make(g, title, seed, key, deck)
            bad, rng_ = check(t, t.info['bpm'] // 4)
            print('%-10s %-18s %s %s' % (fname, title, 'ok' if not bad else 'PROBLEM: ' + '; '.join(bad), rng_))
            ok &= not bad
    sys.exit(0 if ok else 1)
