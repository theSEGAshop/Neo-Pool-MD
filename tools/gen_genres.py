#!/usr/bin/env python3
"""Neo-Pool MD: Synth Pop, Lounge, Funk, Drum and Bass and Ambient (and extra house/trance songs).

Every song gets its own instruments: FM patches are generated per song from family rules (lead, pad,
pluck, bass, bell, keys, stab, organ) with random operator ratios, detune, feedback and envelopes, so
no two songs share a sound. Tempo, swing, key, mode, chords, drum pattern, bass rhythm, chord rhythm,
arpeggio, melody rhythm and whether the theme is played in chords are all chosen per song, from each
genre's own ranges. Drums stay clean: an FM kick, one snare on 2 and 4, 8th-note (or offbeat) hats,
no fills, flams or ghost notes.

Every song is 4:00; a minute is a whole number of 4-bar phrases, so the play timer (1, 2 or 3 minutes)
always cuts on a cadence. The last minute is up a key.

    python3 tools/gen_genres.py            # every genre
    python3 tools/gen_genres.py funk dnb   # some
"""
import os, sys, random
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gen_chiptunes as G
from gen_chiptunes import (n, P, CLEAN, Chord, song, render, GM, K, SN, BS, CH, LD, _NN, _nm, _in, mk, GATE)

OUT = G.OUT

# ----------------------------------------------------------------------------- tempo grid
def grid(bars_per_min, swing=0.0):
    """frames per 16th for a tempo of bars_per_min bars a minute (BPM = 4 x that), with optional swing
    (the first 16th of each pair longer); one minute is always exactly 3600 frames"""
    steps = 16 * bars_per_min
    pair = 7200.0 / steps
    def at(i): return (i // 2) * pair + (i % 2) * pair * (0.5 + swing)
    sp = [int(round(at(i + 1))) - int(round(at(i))) for i in range(steps)]
    assert sum(sp) == 3600 and min(sp) >= 4, (bars_per_min, swing, min(sp))
    return sp

# ----------------------------------------------------------------------------- instrument families
CARR = GM.CARRIERS
FAMILY = {
    #        algs            fb      mod MUL choices        mod TL    carrier env (AR, D1R, D2R, D1L, RR)        fms
    'lead':  ([4, 4, 5, 2],  (3, 6), [1, 2, 3, 1, 4],       (18, 32), ((26, 31), (2, 6), (1, 3), (1, 3), (6, 8)), (0, 2)),
    'pad':   ([4, 5, 5],     (1, 4), [1, 2, 1, 3],          (26, 40), ((11, 17), (1, 3), (0, 1), (1, 3), (4, 6)), (1, 3)),
    'pluck': ([4, 4, 2],     (2, 5), [2, 3, 4, 1, 5],       (22, 34), ((31, 31), (10, 16), (5, 9), (7, 12), (7, 9)), (0, 0)),
    'bass':  ([4, 0, 2, 4],  (3, 6), [1, 2, 1, 0],          (16, 30), ((31, 31), (5, 10), (2, 5), (3, 7), (9, 11)), (0, 0)),
    'bell':  ([4],           (0, 2), [3, 5, 7, 9, 11, 14],  (24, 36), ((31, 31), (6, 10), (2, 4), (12, 15), (6, 7)), (0, 1)),
    'keys':  ([4, 2],        (1, 4), [1, 3, 7, 14, 2],      (24, 40), ((31, 31), (8, 14), (3, 6), (6, 10), (7, 9)), (0, 1)),
    'stab':  ([4, 5],        (4, 7), [1, 2, 1, 3],          (18, 30), ((29, 31), (7, 12), (4, 7), (5, 9), (8, 10)), (0, 1)),
    'organ': ([7],           (1, 4), [1, 2, 4, 3],          (0, 0),   ((31, 31), (6, 11), (1, 3), (3, 6), (8, 10)), (0, 2)),
}

def gen_patch(rng, fam, name):
    algs, fb, muls, mtl, env, fms = FAMILY[fam]
    alg = rng.choice(algs)
    car = CARR[alg]
    ctl = {1: (0, 4), 2: (4, 8), 3: (8, 12), 4: (13, 17)}[len(car)]
    if alg in (0, 1, 2, 3): mtl = (mtl[0] + 8, mtl[1] + 8)           # stacked modulators: keep it from going harsh
    ops = []
    dts = [0, rng.choice([1, 2, 3]), rng.choice([5, 6, 7]), rng.choice([0, 3, 7])]
    rng.shuffle(dts)
    for i in range(4):
        r = lambda a: rng.randint(*a)
        ar, d1r, d2r, d1l, rr = (r(env[0]), r(env[1]), r(env[2]), r(env[3]), r(env[4]))
        if i in car:
            mul = 1 if fam != 'organ' else rng.choice([1, 2, 4, 1])
            tl = r(ctl) if fam != 'organ' else rng.randint(14, 22) + (0 if i == car[0] else 4)
        else:
            mul = rng.choice(muls)
            tl = r(mtl)
            if fam in ('pluck', 'keys', 'bell', 'stab'): d1r = min(31, d1r + rng.randint(1, 4))   # brightness fades first
        ops.append((dts[i], mul, tl, rng.randint(0, 2), ar, 0, d1r, d2r, d1l, rr))
    GM.PATCH[name] = dict(alg=alg, fb=rng.randint(*fb), ams=0, fms=rng.randint(*fms), ops=ops)
    return name

# ----------------------------------------------------------------------------- harmony
MODES = {
    'major':  ({'I': (0, ''), 'ii': (2, 'm'), 'iii': (4, 'm'), 'IV': (5, ''), 'V': (7, ''), 'vi': (9, 'm')}, (0, 2, 4, 5, 7, 9, 11)),
    'minor':  ({'i': (0, 'm'), 'iv': (5, 'm'), 'v': (7, 'm'), 'V': (7, ''), 'VI': (8, ''), 'VII': (10, ''), 'III': (3, '')}, (0, 2, 3, 5, 7, 8, 10)),
    'dorian': ({'i': (0, 'm'), 'ii': (2, 'm'), 'IV': (5, ''), 'v': (7, 'm'), 'bVII': (10, ''), 'bIII': (3, '')}, (0, 2, 3, 5, 7, 9, 10)),
    'mixo':   ({'I': (0, ''), 'ii': (2, 'm'), 'IV': (5, ''), 'v': (7, 'm'), 'bVII': (10, ''), 'vi': (9, 'm')}, (0, 2, 4, 5, 7, 9, 10)),
}
PROGS = {   # A progressions (their last chord is the second minute's cadence), B progressions end on the tonic
    'major':  (['I V vi IV', 'vi IV I V', 'I vi IV V', 'IV I V vi', 'I iii IV V', 'I IV vi V', 'I vi ii V', 'ii V I vi'],
               ['IV V I I', 'vi IV V I', 'ii IV V I', 'IV ii V I', 'iii vi V I']),
    'minor':  (['i VI iv V', 'i VII VI V', 'i iv VI V', 'i VI III VII', 'i VI VII V', 'i iv VII V', 'i III VII VI'],
               ['VI VII V i', 'iv VI V i', 'VI iv V i', 'VII VI V i', 'III VII iv i']),
    'dorian': (['i IV i IV', 'i ii IV i', 'i bVII IV IV', 'i IV bVII v', 'i bIII IV i'],
               ['IV bVII v i', 'bIII IV v i', 'IV v bVII i', 'ii IV bVII i']),
    'mixo':   (['I bVII IV I', 'I bVII IV IV', 'I v IV bVII', 'I IV bVII IV'],
               ['bVII IV v I', 'IV bVII v I', 'ii bVII IV I', 'vi IV bVII I']),
}

# melody rhythms: (step, length) per bar
RHY = {
    's1': [(0, 2), (3, 1), (4, 2), (6, 2), (8, 2), (10, 2), (12, 2), (14, 2)],
    's2': [(0, 2), (3, 1), (4, 2), (6, 4), (10, 2), (12, 4)],
    'q':  [(0, 4), (4, 4), (8, 4), (12, 4)],
    'm':  [(0, 2), (2, 2), (4, 4), (8, 2), (10, 2), (12, 4)],
    'p1': [(0, 2), (2, 2), (4, 2), (6, 2), (8, 4), (12, 4)],
    'p2': [(0, 3), (3, 3), (6, 2), (8, 4), (12, 4)],
    'p3': [(0, 3), (3, 3), (6, 4), (10, 6)],
    'f1': [(0, 1), (2, 1), (3, 2), (6, 1), (7, 2), (10, 2), (12, 1), (14, 2)],
    'f2': [(0, 2), (3, 1), (4, 1), (6, 2), (9, 2), (11, 1), (12, 4)],
    'f3': [(0, 1), (1, 2), (4, 2), (7, 1), (8, 3), (11, 1), (12, 2), (14, 2)],
    'l1': [(0, 6), (6, 2), (8, 8)],
    'l2': [(0, 3), (3, 3), (6, 2), (8, 6), (14, 2)],
    'l3': [(0, 2), (2, 4), (6, 2), (8, 2), (10, 6)],
    'd1': [(0, 4), (6, 2), (8, 6), (14, 2)],
    'd2': [(0, 2), (2, 2), (4, 8), (12, 4)],
    'd3': [(0, 6), (6, 4), (10, 6)],
    'a1': [(0, 16)],
    'a2': [(0, 8), (8, 8)],
    'a3': [(0, 4), (4, 12)],
    'a4': [(0, 12), (12, 4)],
    'end': [(0, 4), (4, 4), (8, 8)],
    'end2': [(0, 8), (8, 8)],
}

# ----------------------------------------------------------------------------- the genres
GSPEC = {
    'pop': dict(
        arp_rate=[2, 1, 2], arp_env=(0, 2, 4, 7),
        bpm=[28, 32], swing=[0.0, 0.0, 0.04], modes=['major', 'major', 'minor'],
        rhythms=['p1', 'p2', 'p3', 'm', 'q', 's1', 's2'], brhythms=['end', 'end2', 'p3'],
        kpat=[(0, 4, 8, 12), (0, 8, 10), (0, 6, 8), (0, 4, 8, 12), (0, 3, 8, 12)], hats=['8', '8', 'off'],
        bass=['oct', 'pulse', 'gallop', 'electro', 'eighths'], chords=['pad', GATE, [2, 6, 10, 14], [0, 3, 6, 8, 11, 14], [0, 6, 8, 14]],
        lead=['lead', 'pluck', 'bell', 'stab', 'organ'], chord=['pad', 'stab', 'keys', 'pluck', 'organ'], bd=['bell', 'keys', 'pad', 'pluck'],
        stack=0.6, riser=True, dropout=True, kick_vel=1.0, snare_vel=1.0, hat_vol=4, arp_vol=12),
    'lounge': dict(
        arp_rate=[2, 4], arp_env=(0, 2, 4, 7),
        bpm=[20, 24, 28], swing=[0.08, 0.1, 0.12, 0.0], modes=['major', 'dorian', 'mixo', 'minor'],
        rhythms=['l1', 'l2', 'l3', 'p3', 'q', 'a3'], brhythms=['end2', 'l1', 'a4'],
        kpat=[(0, 8), (0, 10), (0, 7, 8), (0, 6)], hats=['off', '8'],
        bass=['walk', 'deep', 'walk', 'halfs'], chords=[[0, 6, 10], [2, 8, 14], 'pad', [4, 10], [0, 7]],
        lead=['keys', 'bell', 'lead', 'pluck', 'organ'], chord=['keys', 'pad', 'organ', 'pluck'], bd=['bell', 'keys', 'pad', 'pluck'],
        stack=0.4, riser=False, dropout=False, kick_vel=0.85, snare_vel=0.7, hat_vol=6, arp_vol=13),
    'funk': dict(
        arp_rate=[2, 2, 1], arp_env=(0, 2, 4, 7),
        bpm=[24, 28, 32], swing=[0.06, 0.08, 0.1, 0.0], modes=['dorian', 'mixo', 'minor', 'major'],
        rhythms=['f1', 'f2', 'f3', 's1', 's2', 'm'], brhythms=['end', 'p2', 'f2'],
        kpat=[(0, 7, 10), (0, 3, 10), (0, 6, 10, 14), (0, 10), (0, 3, 8, 11)], hats=['8'],
        bass=['funk', 'jack', 'electro', 'funk', 'eighths'], chords=[[0, 3, 6, 8, 11, 14], [2, 6, 10, 14], [0, 3, 10], [3, 6, 11, 14]],
        lead=['stab', 'lead', 'keys', 'pluck', 'organ'], chord=['keys', 'stab', 'organ', 'pluck'], bd=['keys', 'bell', 'pad'],
        stack=0.6, riser=False, dropout=True, kick_vel=1.0, snare_vel=1.0, hat_vol=4, arp_vol=13),
    'dnb': dict(
        arp_rate=[2, 4], arp_env=(0, 2, 4, 7),
        bpm=[40, 44], swing=[0.0], modes=['minor', 'dorian'],
        rhythms=['d1', 'd2', 'd3', 'q', 'a3', 'p3'], brhythms=['end2', 'a2', 'd3'],
        kpat=[(0, 10), (0, 10, 14), (0, 7, 10), (0, 6, 10)], hats=['8'],
        bass=['reese', 'sync', 'hold', 'deep', 'sync'], chords=['pad', 'pad', [0, 6, 10], [2, 10]],
        lead=['lead', 'bell', 'pad', 'pluck', 'stab'], chord=['pad', 'keys', 'organ'], bd=['bell', 'pad', 'keys'],
        stack=0.4, riser=True, dropout=True, kick_vel=1.0, snare_vel=1.0, hat_vol=4, arp_vol=12),
    'ambient': dict(
        arp_rate=[2, 4], arp_env=(0, 2, 4, 7),
        bpm=[16, 20], swing=[0.0, 0.05], modes=['major', 'minor', 'dorian', 'mixo'],
        rhythms=['a1', 'a2', 'a3', 'a4', 'l1'], brhythms=['a1', 'a2', 'end2'],
        kpat=[(0,), (0, 8), (0, 10)], hats=['off', '8'],
        bass=['hold', 'halfs', 'hold'], chords=['pad', 'pad', [0, 8]],
        lead=['bell', 'pad', 'keys', 'pluck', 'lead'], chord=['pad', 'organ', 'keys'], bd=['bell', 'keys', 'pluck', 'pad'],
        stack=0.4, riser=False, dropout=False, kick_vel=0.8, snare_vel=0.65, hat_vol=6, arp_vol=13),
    'house': dict(
        arp_rate=[1, 2], arp_env=(0, 2, 4, 7),
        bpm=[32, 28], swing=[0.0, 0.03], modes=['minor', 'dorian', 'major'],
        rhythms=['s1', 's2', 'p1', 'm', 'q'], brhythms=['end', 'end2'],
        kpat=[(0, 4, 8, 12)], hats=['8'],
        bass=['oct', 'deep', 'funk', 'electro', 'trop'], chords=[[0, 3, 6, 10, 12], 'pad', [2, 6, 10, 14], GATE],
        lead=['lead', 'bell', 'pluck', 'stab'], chord=['keys', 'pad', 'organ', 'stab'], bd=['pad', 'bell', 'keys'],
        stack=0.5, riser=True, dropout=True, kick_vel=1.0, snare_vel=1.0, hat_vol=4, arp_vol=12),
    'trance': dict(
        arp_rate=[1, 2], arp_env=(0, 2, 4, 7),
        bpm=[36], swing=[0.0], modes=['minor'],
        rhythms=['s1', 's2', 's2', 'q', 'm'], brhythms=['end'],
        kpat=[(0, 4, 8, 12)], hats=['8'],
        bass=['roll'], chords=[[0, 3, 6, 8, 11, 14], GATE], lead=['lead', 'stab', 'pluck', 'bell'],
        chord=['organ', 'stab', 'pluck'], bd=['pad', 'bell'],
        stack=1.0, riser=True, dropout=True, kick_vel=1.0, snare_vel=1.0, hat_vol=4, arp_vol=12),
}

# ----------------------------------------------------------------------------- melodies
def melody(rng, mode, key, A, B, rhythms, brhythms, lo):
    chords, scale0 = MODES[mode]
    def pcs(r): o, q = chords[r]; return {(key + o) % 12, (key + o + (3 if q == 'm' else 4)) % 12, (key + o + 7) % 12}
    def scale(r):
        sc = {(key + d) % 12 for d in scale0}
        if mode == 'minor' and r == 'V': sc = (sc - {(key + 10) % 12}) | {(key + 11) % 12}
        return sc
    def tone(target, r, a, b):
        c = [m for m in range(a, b + 1) if m % 12 in pcs(r)]
        return min(c, key=lambda m: (abs(m - target), rng.random()))
    def step(cur, r, d, a, b):
        sc = scale(r); m = cur + d
        while m % 12 not in sc: m += d
        return m if a <= m <= b else step(cur, r, -d, a, b)
    def bar(kind, r, cur, a, b):
        b = min(b, n('B6')); a = max(n('F4'), min(a, b - 12))
        out = []
        for i, (st, ln) in enumerate(RHY[kind]):
            if i == 0: m = tone(cur + rng.choice([-3, -2, 0, 2, 3, 4]), r, a, b)
            elif i == 1 and kind[0] == 's': m = out[0][1]
            elif i == len(RHY[kind]) - 1 and ln >= 6: m = tone(cur + rng.choice([-2, 0, 2]), r, a, b)
            elif st % 4 == 0: m = tone(cur + rng.choice([-4, -3, 3, 4, 5]), r, a, b)
            else: m = step(cur, r, rng.choice([-1, 1, 1, -2, 2]), a, b)
            out.append((st, m, ln)); cur = m
        return [(st, _nm(m), ln) for st, m, ln in out], cur
    # an 8-bar theme: a motif rhythm, its answer, and a long-note close; the second half sits higher
    r1, r2 = rng.choice(rhythms), rng.choice(rhythms)
    r3 = rng.choice([x for x in rhythms if x != r1] or rhythms)
    shape = [r1, r2, r1, r3, r1, r2, rng.choice(rhythms), rng.choice(brhythms)]
    MA, cur = [], lo + 7
    for k, kind in enumerate(shape):
        lift = 5 if k >= 4 else 0
        b_, cur = bar(kind, A[k % 4], cur + (lift if k == 4 else 0), lo - 2 + lift, lo + 14 + lift)
        MA.append(b_)
    MB, cur = [], lo + 10
    for k in range(4):
        b_, cur = bar(rng.choice(brhythms), B[k], cur + 2, lo + 2, lo + 19); MB.append(b_)
    return MA, MB

# ----------------------------------------------------------------------------- arrangement
def plan_for(B, intro, build, themeA, themeA2, themeB, bd, build2, drop, dropB):
    """sections (first bar, end bar, flags) for a 4-minute song of B bars a minute"""
    plan = []
    # minute 1: intro, build, theme A, theme B ending on the tonic at the minute
    I = 8 if B >= 28 else 4; U = 8 if B >= 40 else 4
    R = B - I - U; Bl = 4 if R <= 12 else 8; Al = R - Bl
    plan += [(0, I, intro), (I, I + U, build), (I + U, I + U + Al, themeA), (I + U + Al, B, themeB)]
    # minute 2: theme again, breakdown, build to a held chord on the minute
    D = 8 if B >= 24 else 4; U2 = 8 if B >= 36 else 4; Al = B - D - U2
    plan += [(B, B + Al, themeA2), (B + Al, B + Al + D, bd), (B + Al + D, 2 * B, build2)]
    # minutes 3 and 4: the drop, theme B to the tonic (the last minute is up a key)
    for m in (2, 3):
        Bl = 4 if B <= 20 else 8; Al = B - Bl
        if B >= 32 and m == 3:                                   # long minutes: A, B, A, B
            h = (Al // 2) // 4 * 4
            plan += [(m * B, m * B + h, drop), (m * B + h, m * B + h + 4, dropB), (m * B + h + 4, (m + 1) * B - 4, drop),
                     ((m + 1) * B - 4, (m + 1) * B, dropB)]
        else:
            plan += [(m * B, m * B + Al, drop), (m * B + Al, (m + 1) * B, dropB)]
    for a, b, _ in plan: assert b > a and (b - a) % 4 == 0, (B, plan)
    return plan

def deal(rng, options, count):
    """options dealt like cards: every option once before any repeats, no option twice running"""
    out = []
    while len(out) < count:
        d = list(dict.fromkeys(map(repr, options))); rng.shuffle(d)
        if out and len(d) > 1 and d[0] == out[-1]: d.append(d.pop(0))
        out += d
    return [eval(x) for x in out[:count]]

DEALT = ['bpm', 'swing', 'modes', 'lead', 'chord', 'bd', 'bass', 'chords', 'kpat', 'hats', 'rhythms', 'arp_rate']

# per-song trims: [carrier TL steps louder (0.75 dB each), modulator TL steps mellower, dB of lift from harder
# notes and louder PSG voices], set from measurements of the chip output against the approved songs
import json
LEVELS_PATH = os.path.join(HERE, 'genre_levels.json')
LEVELS = json.load(open(LEVELS_PATH)) if os.path.exists(LEVELS_PATH) else {}

def trim(name, steps, mellow=0):
    """make a generated patch louder (steps > 0) or quieter by moving its carriers' TL, and less bright
    (mellow > 0) by turning its modulators down"""
    p = GM.PATCH[name]
    ops = [list(o) for o in p['ops']]
    floor = {1: 0, 2: 3, 3: 6, 4: 10}[len(CARR[p['alg']])]     # several carriers at full level would crunch the YM2612
    for i in range(4):
        if i in CARR[p['alg']]: ops[i][2] = max(floor, min(60, ops[i][2] - steps))
        else: ops[i][2] = max(0, min(90, ops[i][2] + mellow))
    p['ops'] = [tuple(o) for o in ops]

def make(genre, title, seed, key, deck=None):
    rng = random.Random(seed)
    S = dict(GSPEC[genre])
    pick = lambda k: deck[k] if deck and k in deck else rng.choice(S[k])
    B = pick('bpm'); swing = pick('swing')
    mode = pick('modes')
    chords_, _ = MODES[mode]
    A = rng.choice(PROGS[mode][0]).split(); Bp = rng.choice(PROGS[mode][1]).split()
    sym = lambda r: _NN[(key + chords_[r][0]) % 12] + chords_[r][1]
    tag = '%s%d' % (genre, seed)
    lead_f = pick('lead'); chord_f = pick('chord'); bd_f = pick('bd')
    lead = gen_patch(rng, lead_f, tag + '_lead')
    chordp = gen_patch(rng, chord_f, tag + '_chord')
    bass = gen_patch(rng, 'bass', tag + '_bass')
    bdl = gen_patch(rng, bd_f, tag + '_bd')
    padp = gen_patch(rng, 'pad', tag + '_pad')
    lv = LEVELS.get(title, 0)
    g_, m_ = (lv, 0) if isinstance(lv, int) else lv[:2]
    lift = 0 if isinstance(lv, int) or len(lv) < 3 else lv[2]          # dB more from the music (not the drums)
    if g_ or m_:
        for nm in (lead, chordp, bass, bdl, padp): trim(nm, g_, m_)
    t = song(title, grid(B, swing), 4 * B, {BS: bass, CH: chordp, LD: lead})
    t.pan = {0: 'C', 1: 'C', 2: 'C', 3: rng.choice(['L', 'C', 'R']), 4: rng.choice(['C', 'C', 'L', 'R'])}
    if t.pan[3] != 'C' and t.pan[4] == t.pan[3]: t.pan[4] = 'C'
    lo = _in(key, rng.choice([62, 65, 67]))
    rh = S['rhythms'] if not deck else [deck['rhythms']] + [x for x in S['rhythms'] if x != deck['rhythms']][:2]
    MA, MB = melody(rng, mode, key, A, Bp, rh, S['brhythms'], lo)
    ton = _nm(_in(key, lo + 5))
    o, q = chords_[A[3]]
    dom = _nm(_in(key + o + (3 if q == 'm' else 4), lo + 5))
    stack = deck['stack'] if deck else rng.random() < S['stack']
    arp = (rng.choice([[0, 1, 2, 3], [0, 2, 1, 3], [0, 1, 2, 3, 2, 1], [0, 1, 2, 1], [3, 2, 1, 0], [0, 2, 3, 1]]),
           S['arp_vol'], rng.choice([0, 1, 1]))
    kp = pick('kpat')
    base = P(CLEAN, arp_rate=pick('arp_rate'), arp_env=S['arp_env'], hats=pick('hats'), kpat=kp, bass=pick('bass'), chords=pick('chords'),
             chord_vel=rng.choice([0.6, 0.66, 0.72]), open=rng.random() < 0.6, second='echo', echo_oct=rng.choice([0, 1]),
             echo_vol=rng.choice([10, 11, 12]), lead_vel=rng.choice([0.8, 0.85, 0.9]), kick_vel=S['kick_vel'],
             snare_vel=S['snare_vel'], hat_vol=S['hat_vol'], psg_vol=rng.choice([11, 12, 13]))
    if base['chords'] in (GATE,) or isinstance(base['chords'], list) and len(base['chords']) >= 6: base['gate_len'] = rng.choice([1, 2])
    if lift:                                       # play harder and lift the PSG voices, up to the chip's limits
        st = lift / 0.75 * 0.05
        base['lead_vel'] = min(1.0, base['lead_vel'] + st); base['chord_vel'] = min(1.0, base['chord_vel'] + st)
        base['bass_vel'] = min(0.95, 0.72 + st)
        down = int(round(lift / 2))
        base['psg_vol'] = max(8, base['psg_vol'] - down); base['echo_vol'] = max(8, base['echo_vol'] - down)
        base['stack_psg'] = max(8, 11 - down)
        arp = (arp[0], max(8, arp[1] - down), arp[2])
    stk = dict(stack=True, chords=None, psg_chords=False, second=None)
    th = lambda **k: P(base, arp=arp, **k)
    intro = P(base, prog='A', crash=False, chords=None, kpat=kp[:2] if len(kp) > 2 else kp)
    build = P(base, prog='A', arp=(arp[0], arp[1] + 1, arp[2]), dropout=S['dropout'], riser=S['riser'])
    themeA = th(prog='A', mel='A')
    themeA2 = th(prog='A', mel='A', **(stk if stack else {}))
    themeB = th(prog='B', mel='B', end_note=ton, **(stk if stack else {}))
    bd = P(base, prog='A', mel='A', kick=False, snare=False, bass='hold', chords='pad', lead_vel=0.75,
           arp=(arp[0], arp[1] + 1, arp[2]), crash=False)
    build2 = P(base, prog='A', arp=arp, end_note=dom)
    drop = th(prog='A', mel='A', **(stk if stack else {}))
    dropB = th(prog='B', mel='B', end_note=ton, **(stk if stack else {}))
    plan = plan_for(B, intro, build, themeA, themeA2, themeB, bd, build2, drop, dropB)
    for b0, b1, f in plan:
        t.instrument(LD, b0 * 16, bdl if f is bd else lead)
        t.instrument(CH, b0 * 16, lead if f.get('stack') else padp if f is bd or f.get('chords') == 'pad' else chordp)
    shift = rng.choice([1, 2, 2, 3])
    render(t, plan, {'A': [mk(sym(r)) for r in A], 'B': [mk(sym(r)) for r in Bp]}, {'A': MA, 'B': MB}, B, 3 * B, shift)
    t.info = dict(genre=genre, bpm=4 * B, swing=swing, mode=mode, key=_NN[key], prog=' '.join(sym(r) for r in A),
                  progB=' '.join(sym(r) for r in Bp), lead=lead_f, chord=chord_f, bd=bd_f, bass=base['bass'],
                  chords=base['chords'], kpat=kp, hats=base['hats'], stack=stack, shift=shift)
    return t

# ----------------------------------------------------------------------------- the songs
NAMES = {
    'pop':     ['NEON CUSHION', 'POCKET ROCKET', 'CHERRY SEVEN', 'ARCADE KISS', 'LASER RACK', 'POLAROID POT',
                'SUGAR BREAK', 'VHS VELVET', 'CHROME CORNER', 'GLITTER CUSHION', 'MIXTAPE MASSE', 'SATIN SPIN', 'TURBO TRICKSHOT'],
    'lounge':  ['VELVET RAIL', 'MARTINI MASSE', 'SMOKE AND CHALK', 'THE LONG REST', 'BRASS RAIL BLUES', 'SIDE SPIN SOIREE',
                'NIGHTCAP', 'TWO CUSHION TANGO', 'GREEN LAMP', 'CORNER BOOTH', 'SMOOTH STROKE', 'LAZY LONG POT', 'BLUE CHALK'],
    'funk':    ['BANK SHOT BOOGIE', 'DOUBLE KISS', 'CROSS CORNER', 'STRUT THE BAIZE', 'SCREW BACK', 'JUMP SHOT JIVE',
                'BREAK AND RUN', 'FUNKY FOUR BALL', 'TOP SPIN', 'SPIN DOCTOR', 'KISS AND RUN', 'HUSTLE ROLL', 'BOOGIE BREAK'],
    'dnb':     ['BREAK OFF', 'RED TO BLACK', 'SAFETY SHOT', 'CANNON RUN', 'SNOOKERED', 'LIGHTSPEED BREAK',
                'MAXIMUM BREAK', 'POWER DRIVE', 'CLEAR THE TABLE', 'FULL TILT', 'RAPID FIRE', 'DEEP SCREW', 'BLACK BALL RUSH'],
    'ambient': ['STILL TABLE', 'DUST ON THE BAIZE', 'LAMP LIGHT', 'THE QUIET FRAME', 'FELT AND STARS', 'AFTER HOURS',
                'SLOW ROLL', 'CHALK CLOUDS', 'LAST BALL', 'NIGHT TABLE', 'SOFT CUSHION', 'MOONLIT BAIZE', 'QUIET POCKET'],
    'house':   ['SUPERNOVA SCREW', 'SATURN SPIN', 'QUASAR CUSHION'],
    'trance':  ['EVENT HORIZON', 'GRAVITY POT', 'NIGHT RACK'],
}
FIRST = {'pop': 6, 'lounge': 6, 'funk': 6, 'dnb': 6, 'ambient': 6}             # the first batch, made 2026-11-26
COUNT = {'pop': 13, 'lounge': 13, 'funk': 13, 'dnb': 13, 'ambient': 13, 'house': 1, 'trance': 1}   # fits the ROM: about 3.86 MB by tools/xgm2_estimate.py

def songs_for(genre, count):
    rng = random.Random({'pop': 11, 'lounge': 22, 'funk': 33, 'dnb': 44, 'ambient': 55, 'house': 66, 'trance': 77}[genre])
    keys = list(range(12)); rng.shuffle(keys)
    S = GSPEC[genre]
    # the first FIRST songs were dealt as one hand; songs added later are dealt from a second hand, so adding
    # songs never changes the ones already in the game
    c1 = min(count, FIRST.get(genre, count))
    decks = {k: deal(rng, S[k], c1) for k in DEALT}
    st = [True] * round(c1 * S['stack']) + [False] * (c1 - round(c1 * S['stack'])); rng.shuffle(st)
    if count > c1:
        rng2 = random.Random(rng.random() + 0.5)
        more = count - c1
        d2 = {k: deal(rng2, S[k], more) for k in DEALT}
        for k in DEALT: decks[k] += d2[k]
        st2 = [True] * round(more * S['stack']) + [False] * (more - round(more * S['stack'])); rng2.shuffle(st2)
        st += st2
        keys = keys + [k for k in rng2.sample(range(12), 12)]
    out = []
    for i in range(count):
        seed = 1000 * (list(NAMES).index(genre) + 1) + i
        deck = {k: decks[k][i] for k in DEALT}; deck['stack'] = st[i]
        out.append(('%s_%d' % (genre, i + (13 if genre in ('house', 'trance') else 1)), NAMES[genre][i], seed, keys[i % len(keys)], deck))
    return out

def build(genre, count):
    res = []
    for fname, title, seed, key, deck in songs_for(genre, count):
        t = make(genre, title, seed, key, deck)
        size = t.write(os.path.join(OUT, fname + '.vgm'))
        res.append((fname, t, size))
    return res

if __name__ == '__main__':
    only = sys.argv[1:] or [g for g in COUNT if COUNT[g]]
    for g in only:
        for fname, t, size in build(g, COUNT[g]):
            i = t.info
            print('%-10s %-18s %3d BPM %-6s %-2s %-14s lead %-5s chords %-5s bass %-7s stack %d  VGM %6d' %
                  (fname, t.title, i['bpm'], i['mode'], i['key'], i['prog'], i['lead'], i['chord'], i['bass'], i['stack'], size))
