#!/usr/bin/env python3
"""TSS Studios boot splash ("Trick Shot"): art, timeline and jingle.

The lamp flickers on over a table, the cue feathers and strikes, the cue ball goes three cushions
lighting "T", "S" and "S Studios" (TSS in gold), cuts the 8-ball into the corner pocket, the pocket spits it out to
land as the "o", every pocket fires a coloured ball that lands in a row under the name, a wave runs
along them, the name shines, PRESENTS comes up, the table dims - then the whole scene rewinds like a
tape and the lamp flickers off to black.

Outputs (deterministic, re-run after changing anything here):
  res/splash_art.h     tiles, tile maps, palettes, sprite tables and the per-frame timeline (src/splash.c)
  res/music/splash.vgm the jingle: YM2612 FM 1-5 + PSG tones + noise, no PCM, for SGDK's XGM2 driver
Needs numpy + scipy (tools/gen_music.py is imported for its VGM writer).
Run:  python3 tools/gen_splash.py
"""
import math, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import gen_music as GM                                   # Song (VGM writer), PATCH, CARRIERS, hz

W, H = 320, 224
FPS = 60

def md(r, g, b):
    return (r, g, b)
def mdword(c):
    r, g, b = c
    return (b << 9) | (g << 5) | (r << 1)

# ============================================================================== logo geometry
GLYPH = {
 't': [".##....", ".##....", ".##....", "######.", ".##....", ".##....", ".##....", ".##....", ".##..##", "..####."],
 'h': ["##.....", "##.....", "##.....", "##.###.", "###..##", "##...##", "##...##", "##...##", "##...##", "##...##"],
 'e': [None, None, None, ".#####.", "##...##", "##...##", "#######", "##.....", "##...##", ".#####."],
 'S': [".#####.", "##...##", "##.....", "##.....", ".#####.", ".....##", ".....##", ".....##", "##...##", ".#####."],
 'E': ["#######", "##.....", "##.....", "##.....", "######.", "##.....", "##.....", "##.....", "##.....", "#######"],
 'G': [".#####.", "##...##", "##.....", "##.....", "##.####", "##...##", "##...##", "##...##", "##...##", ".######"],
 'A': ["..###..", ".##.##.", "##...##", "##...##", "##...##", "#######", "##...##", "##...##", "##...##", "##...##"],
 's': [None, None, None, ".######", "##.....", "##.....", ".#####.", ".....##", ".....##", "######."],
 'p': [None, None, None, "######.", "##...##", "##...##", "##...##", "##...##", "######.", "##.....", "##.....", "##....."],
 'T': ["#######", "#######", "..###..", "..###..", "..###..", "..###..", "..###..", "..###..", "..###..", "..###.."],
 'u': [None, None, None, "##...##", "##...##", "##...##", "##...##", "##...##", "##..###", ".###.##"],
 'd': [".....##", ".....##", ".....##", ".###.##", "##..###", "##...##", "##...##", "##...##", "##..###", ".###.##"],
 'i': ["..##...", "..##...", None, ".###...", "..##...", "..##...", "..##...", "..##...", "..##...", ".####.."],
}
WORD = "TSS Studios"               # 11 cells like the old name, the o (index 9) in the same place
SC, PITCH = 3, 24
LX, LY = 24, 80                    # tile aligned: every letter owns 3 tile columns, the logo rows 10-14
O_INDEX = 9
O_C = (LX + O_INDEX * PITCH + 10.5, LY + 6 * SC + 1.5)
# per-letter nudges (px) so the gaps either side of the 8-ball match: "Studi" 4 right, the last s 2 right
# (3.5 px each side of the ball; the letters keep 3 px between them)
XOFF = {4: 4, 5: 4, 6: 4, 7: 4, 8: 4, 10: 2}
O_R = 11
WORDS = [(0, 1), (1, 2), (2, 11)]  # letter ranges lit by cushions 1, 2, 3: T, S, S + Studios
PRESENTS_Y = 176                   # tile row 22
PRESENTS = "PRESENTS"
SMALL = {'P': ["####.", "#...#", "#...#", "####.", "#....", "#....", "#...."],
         'R': ["####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"],
         'E': ["#####", "#....", "#....", "####.", "#....", "#....", "#####"],
         'S': [".####", "#....", "#....", ".###.", "....#", "....#", "####."],
         'N': ["#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#", "#...#"],
         'T': ["#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."]}

# ============================================================================== timeline
R = 8.0
TOP, BOT = 20.0, 204.0             # cushion lines for a ball centre (12 px rails + radius)
P0 = (60.0, 140.0)
POCKETS = [(12, 12), (160, 9), (308, 12), (12, 212), (160, 215), (308, 212)]

def lamp_level(g):
    if g < 8: return 0.0
    if g < 10: return 1.0
    if g < 15: return 0.0
    if g < 17: return 0.55
    if g < 21: return 0.0
    if g < 27: return 1.0
    if g < 29: return 0.3
    return min(1.0, 0.6 + (g - 29) * 0.04)

def timeline():
    k = (252.0 - P0[0]) / ((P0[1] - TOP) + (BOT - TOP) * 2 + 40.0)
    path = [P0]
    x = P0[0] + k * (P0[1] - TOP); path.append((x, TOP))
    x += k * (BOT - TOP); path.append((x, BOT))
    x += k * (BOT - TOP); path.append((x, TOP))
    contact = (x + k * 40.0, TOP + 40.0)
    path.append(contact)
    pocket = (309.0, 211.0)
    B = contact
    for _ in range(30):
        ux, uy = pocket[0] - B[0], pocket[1] - B[1]; d = math.hypot(ux, uy)
        B = (contact[0] + 2 * R * ux / d, contact[1] + 2 * R * uy / d)
    seg = [math.dist(path[i], path[i + 1]) for i in range(len(path) - 1)]
    cum = [0]
    for s in seg: cum.append(cum[-1] + s)
    STRIKE = 112
    v0, v1 = 10.5, 4.0
    acc = (v0 * v0 - v1 * v1) / (2 * cum[-1])
    hitf = STRIKE + (v0 - v1) / acc
    ev = {'strike': STRIKE}
    for i in range(1, 4):
        ev['cushion%d' % i] = round(STRIKE + (v0 - math.sqrt(v0 * v0 - 2 * acc * cum[i])) / acc)
    ev['hit'] = round(hitf)
    tx, ty = -(B[1] - contact[1]), (B[0] - contact[0]); tl = math.hypot(tx, ty)
    din = (contact[0] - path[3][0], contact[1] - path[3][1])
    if tx * din[0] + ty * din[1] < 0: tx, ty = -tx, -ty
    tx, ty = tx / tl, ty / tl
    POCK = hitf + 20; SPIT0 = POCK + 26; SPIT1 = SPIT0 + 40
    ev['pocket'] = round(POCK); ev['spit'] = round(SPIT0); ev['land'] = round(SPIT1)
    PP = [(160.0, 9.0), (308.0, 12.0), (308.0, 212.0), (160.0, 215.0), (12.0, 212.0), (12.0, 12.0), (160.0, 9.0),
          (308.0, 12.0)]
    PAR0 = round(SPIT1) + 16
    parade = []
    for kk in range(len(PRESENTS)):                # one ball a letter of PRESENTS, landing left to right
        f0 = PAR0 + kk * 8
        parade.append(dict(id=kk + 1, f0=f0, f1=f0 + 26, sx=PP[kk][0], sy=PP[kk][1], tx=160 + (kk - 3.5) * 22, ty=152))
        ev['erupt%d' % kk] = f0; ev['rail_land%d' % kk] = f0 + 26
    WAVE = parade[-1]['f1'] + 12
    SHINE = WAVE + 16
    DIM0 = WAVE + 40
    FW_END = DIM0 + 70
    ev.update(wave=WAVE, shine=SHINE, dim0=DIM0, fw_end=FW_END)
    rw = []
    g = float(FW_END)
    while g > 0:
        g -= 1 + 4.5 * min(1.0, g / 140)
        rw.append(max(0, round(g)))
    ux0, uy0 = path[1][0] - P0[0], path[1][1] - P0[1]; ul = math.hypot(ux0, uy0); ux0 /= ul; uy0 /= ul

    def stick_pull(g):
        s = STRIKE
        if g < 44: return None
        if g < 56: return 60 - (g - 44) * 4.5
        if g < 88: return 6 + 3 * (1 - math.cos(2 * math.pi * ((g - 56) % 16) / 16))
        if g < 104: return 6 + (g - 88) * 1.0
        if g < 108: return 22
        if g < s: return 22 - (g - 108) * 5.5
        if g < s + 8: return -(g - s) * 0.8
        return None

    frames = []
    for g in range(FW_END + 1):
        fr = {}
        # cue ball
        if g < STRIKE: c = P0
        elif g < hitf:
            t = g - STRIKE; s = v0 * t - acc * t * t / 2
            i = max(j for j in range(len(cum) - 1) if cum[j] <= s)
            u = (s - cum[i]) / seg[i]
            c = (path[i][0] + (path[i + 1][0] - path[i][0]) * u, path[i][1] + (path[i + 1][1] - path[i][1]) * u)
        else:
            t = min(g - hitf, 16); s = 1.6 * t - 0.05 * t * t
            c = (contact[0] + tx * s, contact[1] + ty * s)
        dim = round(max(0.0, min(1.0, (g - DIM0) / 18)) * 7)
        fr['cue'] = (c[0], c[1], 0, 8 if dim <= 3 else 0, 0)
        # 8-ball
        if g < hitf: e = (B[0], B[1], 0, 1.0, 1)
        elif g < POCK:
            u = (g - hitf) / (POCK - hitf); ee = 1 - (1 - u) ** 1.6
            sc = 1.0 if u < 0.8 else 1 - (u - 0.8) * 2.5
            e = (B[0] + (pocket[0] - B[0]) * ee, B[1] + (pocket[1] - B[1]) * ee, 0, sc, 1)
        elif g < SPIT0: e = (0, 0, 0, 0, 0)
        else:
            u = min(1.0, (g - SPIT0) / (SPIT1 - SPIT0))
            x = pocket[0] + (O_C[0] - pocket[0]) * u
            y = pocket[1] + (O_C[1] - pocket[1]) * u
            z = 70 * 4 * u * (1 - u)
            sc = 0.6 + 0.4 * min(1, u * 3) + (O_R / R - 1) * u
            if u >= 1:
                t = g - SPIT1; z = max(0.0, 8 * math.exp(-t / 9) * abs(math.sin(t * 0.33)))
            e = (x, y, z, sc, 1)
        fr['eight'] = (e[0], e[1], e[2], max(4, min(11, round(8 * e[3]))) if e[4] else 0, EIGHT_ID)
        # the parade
        par = []
        for kk, p in enumerate(parade):
            if g < p['f0']: par.append((0, 0, 0, 0, p['id'])); continue
            u = min(1.0, (g - p['f0']) / (p['f1'] - p['f0']))
            x = p['sx'] + (p['tx'] - p['sx']) * u; y = p['sy'] + (p['ty'] - p['sy']) * u
            z = 56 * 4 * u * (1 - u)
            sc = 0.5 + 0.5 * min(1, u * 2.5)
            if u >= 1:
                t = g - p['f1']
                z = 4 * math.exp(-t / 4) * abs(math.sin(t * 0.6)) if t < 10 else 0
                wt = g - (WAVE + kk * 4)
                if 0 <= wt < 12: z = 7 * math.sin(math.pi * wt / 12)
            par.append((x, y, z, max(4, min(8, round(8 * sc))), p['id']))
        fr['parade'] = par
        # words: lit from their cushion, with a neon flicker on frames 2, 3 and 6
        wb = 0
        for wi in range(3):
            d = g - ev['cushion%d' % (wi + 1)]
            if d >= 0 and d not in (2, 3, 6): wb |= 1 << wi
        if ev['cushion3'] <= g < ev['land']:
            wb |= 8 | (16 if (g >> 3) & 1 else 0)
        fr['words'] = wb
        fr['lamp'] = round(lamp_level(g) * 7)
        fr['dim'] = dim
        sp = stick_pull(g)
        fr['stick'] = 127 if sp is None else int(round(sp))
        t = g - SHINE
        fr['shine'] = int(round(-40 + t * 11)) if 0 <= t <= 40 else -999
        t = g - SHINE - 6
        kq = min(1.0, t / 16) if t >= 0 else -1
        fr['presents'] = 0 if kq < 0 else min(len(PRESENTS), math.ceil(kq * 1.2 * len(PRESENTS)))
        frames.append(fr)
    return dict(frames=frames, rw=rw, ev=ev, p0=P0, u=(ux0, uy0), parade=parade, hitf=hitf)

# ============================================================================== palettes
FELT = [md(0, 2, 1), md(0, 3, 1), md(0, 3, 2), md(0, 4, 2)]
PAL0 = [md(0, 0, 0)] + FELT + [md(0, 2, 1),                          # 0 backdrop, 1-4 felt, 5 cushion
        md(2, 1, 0), md(4, 3, 1), md(3, 2, 1), md(3, 1, 0),          # 6-9 wood: dark, highlight, A, B
        md(0, 0, 0), md(0, 1, 0), md(7, 6, 5),                      # 10 pocket, 11 pocket rim, 12 sights
        md(0, 0, 0), md(0, 0, 0), md(0, 0, 0)]
IVORY = [md(7, 7, 7), md(7, 6, 6), md(6, 5, 4), md(4, 4, 3)]
GOLD = [md(7, 7, 4), md(7, 5, 1), md(6, 4, 1), md(4, 2, 0)]
PAL2 = [md(0, 0, 0)] + FELT + IVORY + GOLD + [md(0, 1, 0), md(0, 2, 1), md(6, 6, 6)]   # 13-14 logo shadow, 15 PRESENTS
BALLC = {1: (232, 192, 32), 2: (32, 80, 216), 3: (216, 32, 32), 4: (112, 48, 176), 5: (240, 120, 24), 6: (24, 160, 64),
         7: (144, 32, 32)}
def q3(v): return max(0, min(7, int(round(v / 36))))
PAL1 = [md(0, 0, 0)]
for kk in range(1, 8):
    r, g, b = BALLC[kk]
    PAL1.append((q3(r), q3(g), q3(b)))
    PAL1.append((q3(r * 0.55), q3(g * 0.55), q3(b * 0.55)))
PAL1.append(md(7, 7, 7))                                             # 15 specular
PAL3 = [md(0, 0, 0), md(0, 0, 0), md(1, 1, 1), md(2, 2, 2), md(4, 4, 4), md(7, 7, 6), md(7, 7, 7),   # 1-3 black ramp, 4-6 cue
        md(1, 2, 6), md(7, 5, 3), md(5, 3, 1), md(2, 1, 0),           # 7 tip, 8-10 stick wood
        md(7, 7, 5), md(7, 7, 7), md(7, 7, 7), md(7, 7, 7), md(0, 0, 0)]   # 11 ring dots, 12 VCR, 13 -, 14 highlight op, 15 shadow op
# palette slots that dim with the table (felt rate / wood rate); the rest keep full brightness
DIM_FELT = [(0, i) for i in (1, 2, 3, 4, 5, 11)] + [(2, i) for i in (1, 2, 3, 4, 13, 14)]
DIM_WOOD = [(0, i) for i in (6, 7, 8, 9, 12)]

# ============================================================================== background art
BAY4 = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
def hashf(x, y):
    h = (x * 374761393 + y * 668265263) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFFFFFF) / 4294967296.0

def table_pixels():
    """PAL0 indices, 320x224"""
    px = [[0] * W for _ in range(H)]
    for y in range(H):
        for x in range(W):
            dx, dy = (x - 160) / 210, (y - 112) / 160
            v = 1 - 0.3 * (dx * dx + dy * dy)
            t = max(0.0, min(2.999, (v - 0.74) / 0.26 * 3))
            i = int(t + BAY4[y & 3][x & 3] / 16.0 - 0.0)
            px[y][x] = 1 + max(0, min(3, i))
    T = 12
    for y in range(H):
        for x in range(W):
            d = min(x, y, W - 1 - x, H - 1 - y)
            if d < T:
                if d < 2: c = 6
                elif d == 2: c = 7
                elif d < T - 3: c = 8 if hashf(x >> 2, y) > 0.45 else 9
                else: c = 5
                px[y][x] = c
    for (cx, cy) in POCKETS:
        for y in range(cy - 11, cy + 12):
            for x in range(cx - 11, cx + 12):
                if 0 <= x < W and 0 <= y < H:
                    r = math.hypot(x - cx, y - cy)
                    if r < 9.5: px[y][x] = 10
                    elif r < 11: px[y][x] = 11
    for (sx, sy) in [(80, 4), (240, 4), (80, 219), (240, 219), (4, 112), (315, 112), (40, 4), (120, 4), (200, 4), (280, 4),
                     (40, 219), (120, 219), (200, 219), (280, 219), (4, 56), (4, 168), (315, 56), (315, 168)]:
        for y in (-1, 0, 1):
            for x in (-1, 0, 1):
                if not (x and y): px[sy + y][sx + x] = 12
    return px

def letter_cells(ch):
    out = []
    for r, row in enumerate(GLYPH[ch]):
        if row is None: continue
        for c, v in enumerate(row):
            if v == '#': out.append((c, r))
    return out

def cell_colour(i, c, r):
    g = GLYPH[WORD[i]]
    def has(cc, rr): return 0 <= rr < len(g) and g[rr] is not None and 0 <= cc < len(g[rr]) and g[rr][cc] == '#'
    gold = i <= 2                          # TSS
    k = 0 if r <= 2 else 1 if r <= 8 else 2
    if WORD[i].islower() and r >= 3: k = 0 if r <= 5 else 1 if r <= 8 else 2
    return gold, k, not has(c, r - 1), not has(c, r + 1), not has(c - 1, r), not has(c + 1, r)

def logo_layer(base):
    """returns (pixels in PAL2 indices or None per pixel, word id per pixel): felt copied from the table,
    the logo's drop shadow and the letters with their bevel."""
    lay = [[None] * W for _ in range(H)]
    wid = [[-1] * W for _ in range(H)]
    def word_of(i):
        for w, (a, b) in enumerate(WORDS):
            if a <= i < b: return w
        return -1
    for i, ch in enumerate(WORD):
        if ch in 'o ': continue
        x0 = LX + i * PITCH + XOFF.get(i, 0)
        w = word_of(i)
        for (c, r) in letter_cells(ch):
            for yy in range(SC):
                for xx in range(SC):
                    x, y = x0 + c * SC + xx + 2, LY + r * SC + yy + 3
                    lay[y][x] = 13 if base[y][x] <= 2 else 14
                    wid[y][x] = w
        for (c, r) in letter_cells(ch):
            gold, k, up, dn, lf, rt = cell_colour(i, c, r)
            ramp = 9 if gold else 5
            for yy in range(SC):
                for xx in range(SC):
                    col = k
                    if (up and yy == 0) or (lf and xx == 0): col = 0
                    if (dn and yy == SC - 1) or (rt and xx == SC - 1): col = 3
                    x, y = x0 + c * SC + xx, LY + r * SC + yy
                    lay[y][x] = ramp + col
                    wid[y][x] = w
    pw = len(PRESENTS) * 6 - 1
    px0 = 160 - (pw >> 1)
    for i, ch in enumerate(PRESENTS):
        for r, row in enumerate(SMALL[ch]):
            for c, v in enumerate(row):
                if v == '#':
                    x, y = px0 + i * 6 + c, PRESENTS_Y + r
                    lay[y][x] = 15; wid[y][x] = 3
    return lay, wid, px0

MASK_W = (W - LX + 7) // 8

def shine_mask():
    lay, _, _ = logo_layer(table_pixels())
    out = []
    for y in range(40):
        for bx in range(MASK_W):
            v = 0
            for k in range(8):
                x = LX + bx * 8 + k
                l = lay[LY + y][x] if x < W else None
                if l is not None and 5 <= l <= 12: v |= 0x80 >> k
            out.append(v)
    return out

# ============================================================================== tiles
def tile_bytes(px):
    out = []
    for y in range(8):
        v = 0
        for x in range(8):
            v = (v << 4) | (px[y * 8 + x] & 15)
        out.append(v)
    return tuple(out)

class Pool:
    def __init__(self):
        self.tiles, self.index = [], {}
    def add(self, t, dedupe=True):
        if dedupe and t in self.index: return self.index[t]
        self.index.setdefault(t, len(self.tiles))
        self.tiles.append(t)
        return len(self.tiles) - 1

def build_planes():
    base = table_pixels()
    lay, wid, px0 = logo_layer(base)
    pool = Pool()
    pool.add(tuple([0] * 8))
    bmap, lmap, cellw = [], [], []
    for ty in range(28):
        for tx in range(40):
            px = [base[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)]
            bmap.append(pool.add(tile_bytes(px)) | (0 << 13))
            ws = set(wid[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)) - {-1}
            if ws:
                assert len(ws) == 1, (tx, ty, ws)
                w = ws.pop()
                felt_to_p2 = {1: 1, 2: 2, 3: 3, 4: 4}
                lp = []
                for y in range(8):
                    for x in range(8):
                        v = lay[ty * 8 + y][tx * 8 + x]
                        if v is None:
                            b = base[ty * 8 + y][tx * 8 + x]
                            assert b in felt_to_p2, ('logo over non-felt', tx, ty, b)
                            v = felt_to_p2[b]
                        lp.append(v)
                lmap.append(pool.add(tile_bytes(lp)) | (2 << 13))
                if w == 3:
                    cellw.append(0x10 + max(0, min(15, (tx * 8 + 4 - px0) // 6)))   # PRESENTS: letter index under the cell
                else:
                    cellw.append(w)
            else:
                lmap.append(0)
                cellw.append(0xFF)
    return pool.tiles, bmap, lmap, cellw

# ------------------------------------------------------------------------------ sprites
L = (-0.48, -0.62, 0.62)
EIGHT_GLYPH = [".#.", "#.#", ".#.", "#.#", ".#."]
def ball_image(rad, bid, S):
    """S x S palette indices; bid 0 cue (PAL3), 8 eight-ball (PAL3), 1-7 solids (PAL1)"""
    img = [[0] * S for _ in range(S)]
    cx = cy = S / 2
    for y in range(S):
        for x in range(S):
            dx, dy = (x + 0.5 - cx) / rad, (y + 0.5 - cy) / rad
            d2 = dx * dx + dy * dy
            if d2 > 1: continue
            nz = math.sqrt(1 - d2)
            l = max(0.0, dx * L[0] + dy * L[1] + nz * L[2])
            k = 0.28 + 0.85 * l
            sp = max(0.0, dx * -0.36 + dy * -0.46 + nz * 0.81) ** 24 * 1.1
            disc = bid == 8 and rad >= 10 and (dx + 0.12) ** 2 + (dy + 0.14) ** 2 < 0.2
            if bid == 0:
                v = 6 if sp > 0.45 else 5 if k >= 0.7 else 4
            elif bid == 8:
                if disc: v = 6 if sp > 0.45 else 5
                else: v = 6 if sp > 0.45 else 3 if k >= 0.95 else 2 if k >= 0.55 else 1
            else:
                v = 15 if sp > 0.45 else (bid * 2 - 1) if k >= 0.72 else bid * 2
            img[y][x] = v
    if bid == 8 and rad >= 10:
        gx, gy = round(cx - 0.12 * rad - 1.5), round(cy - 0.14 * rad - 2.5)
        for j, row in enumerate(EIGHT_GLYPH):
            for i, v in enumerate(row):
                if v == '#': img[gy + j][gx + i] = 1
    return img

EIGHT_ID = 9                         # sprite table row of the 8-ball (1-8: the PRESENTS balls)

def parade_image(rad, kk, S):
    """PRESENTS ball kk: colours 1-7 in turn (the eighth a yellow stripe, as there is no eighth colour), with
    a white spot carrying its letter once it is big enough to read (radius 7 and 8)"""
    col = kk % 7 + 1
    img = ball_image(rad, col, S)
    cx = cy = S / 2
    if kk >= 7:                                       # stripe: white caps above and below the band
        for y in range(S):
            for x in range(S):
                dy = (y + 0.5 - cy) / rad
                if img[y][x] and abs(dy) > 0.5: img[y][x] = 15
    if rad >= 7:
        dr = rad * 0.66
        for y in range(S):
            for x in range(S):
                if img[y][x] and (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 < dr * dr: img[y][x] = 15
        g = SMALL[PRESENTS[kk]]
        x0, y0 = int(cx - 2.5), int(cy - 3.5)
        for j, row in enumerate(g):
            for i, v in enumerate(row):
                if v == '#': img[y0 + j][x0 + i] = col * 2
    return img

def sprite_tiles(img, wt, ht):
    """column-major tile order, as the VDP expects for a multi-tile sprite"""
    out = []
    for tx in range(wt):
        for ty in range(ht):
            out.append(tile_bytes([img[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)]))
    return out

def build_sprites(u):
    pool = []                       # no dedupe: sprites need runs of consecutive tiles
    def put(tiles):
        i = len(pool); pool.extend(tiles); return i
    ball = {}                       # (id, r) -> (tile, size)
    for bid in range(EIGHT_ID + 1):
        radii = [8] if bid == 0 else range(4, 12) if bid == EIGHT_ID else range(4, 9)
        for rad in radii:
            S = 16 if rad <= 8 else 24
            img = ball_image(rad, bid, S) if bid == 0 else ball_image(rad, 8, S) if bid == EIGHT_ID else parade_image(rad, bid - 1, S)
            ball[(bid, rad)] = (put(sprite_tiles(img, S // 8, S // 8)), S // 8)
    shadow = []                     # (tile, w tiles, h tiles): as narrow as each size allows (pixels per line)
    for ax in range(5, 17):
        ay = (ax - 1) * 0.6 + 1
        wt = 2 if ax <= 8 else 3 if ax <= 12 else 4
        ht = 2 if ay <= 8 else 3
        Wp, Hp = wt * 8, ht * 8
        img = [[0] * Wp for _ in range(Hp)]
        for y in range(Hp):
            for x in range(Wp):
                if ((x + 0.5 - Wp / 2) / ax) ** 2 + ((y + 0.5 - Hp / 2) / ay) ** 2 < 1: img[y][x] = 15
        shadow.append((put(sprite_tiles(img, wt, ht)), wt, ht))
    ring = []
    for ph in range(2):
        img = [[0] * 24 for _ in range(24)]
        for a in range(28):
            if a % 2 != ph: continue
            t = a / 28 * 2 * math.pi
            img[int(12 + math.sin(t) * O_R)][int(12 + math.cos(t) * O_R)] = 11
        ring.append(put(sprite_tiles(img, 3, 3)))
    vcr = ["#.....#.....", "##....##....", "###...###...", "####..####..", "###...###...", "##....##....", "#.....#....."]
    img = [[0] * 16 for _ in range(8)]
    for y, row in enumerate(vcr):
        for x, v in enumerate(row):
            if v == '#': img[y][11 - x] = 12        # pointing left: rewind
    vcr_t = put(sprite_tiles(img, 2, 1))
    # shine: a 7 px band slanted like the mockup's, highlight operator (colour 14)
    img = [[0] * 32 for _ in range(40)]
    for y in range(40):
        for x in range(32):
            if 0 <= x - y * 0.6 < 7: img[y][x] = 14
    shine_a = put(sprite_tiles([r for r in img[:32]], 4, 4))
    shine_b = put(sprite_tiles([r for r in img[32:40]], 4, 1))
    # the cue stick at its one angle, cut into 8-line strips (relative to the tip)
    ux, uy = u
    pix = {}
    LEN = 150
    for s in range(LEN):
        if s < 2: c = 7
        elif s < 5: c = 5
        elif s < LEN * 0.62: c = 8
        else: c = 10
        if LEN * 0.6 < s < LEN * 0.64: c = 1
        if LEN * 0.62 <= s < LEN * 0.7: c = 9
        for w in (-1, 0):
            x = -ux * s - uy * w
            y = -uy * s + ux * w
            pix[(int(math.floor(x)), int(math.floor(y)))] = c
    ys = [p[1] for p in pix]; y0 = min(ys); y1 = max(ys)
    strips = []
    yb = y0
    while yb <= y1:
        xs = [p[0] for p in pix if yb <= p[1] < yb + 8]
        if xs:
            xa = min(xs); xb = max(xs)
            wt = (xb - xa) // 8 + 1
            assert wt <= 4
            img = [[0] * (wt * 8) for _ in range(8)]
            for (x, y), c in pix.items():
                if yb <= y < yb + 8 and xa <= x < xa + wt * 8: img[y - yb][x - xa] = c
            strips.append((xa, yb, wt, put(sprite_tiles(img, wt, 1))))
        yb += 8
    return pool, ball, shadow, ring, vcr_t, (shine_a, shine_b), strips

# ============================================================================== jingle (VGM)
def gm_op(o):
    mul, tl, ar, d1r, d1l, d2r, rr = o
    return (0, mul, tl, 1, ar, 0, d1r, d2r, d1l, rr)   # DT, MUL, TL, RS, AR, AM, D1R, D2R, D1L, RR
SPL_PATCH = {
    'marimba': dict(alg=4, fb=3, ops=[(4, 34, 31, 17, 15, 0, 12), (1, 2, 31, 10, 15, 0, 9), (9, 46, 31, 20, 15, 0, 12), (2, 14, 31, 12, 15, 0, 9)]),
    'bell':    dict(alg=4, fb=0, ops=[(7, 30, 31, 9, 15, 0, 8), (2, 4, 31, 6, 15, 0, 6), (13, 40, 31, 11, 15, 0, 8), (1, 10, 31, 7, 15, 0, 6)]),
    'brass':   dict(alg=4, fb=5, ops=[(1, 22, 21, 5, 3, 3, 8), (1, 2, 23, 3, 2, 2, 8), (2, 32, 21, 5, 3, 3, 8), (1, 8, 22, 3, 2, 2, 8)]),
    'bass':    dict(alg=4, fb=4, ops=[(1, 24, 31, 13, 8, 4, 10), (1, 2, 31, 6, 4, 2, 10), (2, 36, 31, 12, 8, 4, 10), (1, 8, 31, 6, 4, 2, 10)]),
    'thock':   dict(alg=4, fb=6, ops=[(1, 12, 31, 22, 15, 0, 15), (1, 0, 31, 16, 15, 0, 14), (5, 24, 31, 24, 15, 0, 15), (1, 6, 31, 18, 15, 0, 14)]),
    'click':   dict(alg=4, fb=7, ops=[(9, 20, 31, 26, 15, 0, 15), (5, 6, 31, 21, 15, 0, 15), (12, 30, 31, 26, 15, 0, 15), (7, 10, 31, 22, 15, 0, 15)]),
    'pad':     dict(alg=5, fb=3, ops=[(1, 34, 16, 2, 2, 1, 6), (1, 14, 14, 2, 2, 1, 6), (2, 22, 13, 2, 2, 1, 6), (1, 16, 15, 2, 2, 1, 6)]),
}
for n, p in SPL_PATCH.items():
    GM.PATCH['spl_' + n] = dict(alg=p['alg'], fb=p['fb'], ams=0, fms=2 if n == 'pad' else 0, ops=[gm_op(o) for o in p['ops']])
PRIO = {'bass': 5, 'thock': 4, 'brass': 4, 'marimba': 3, 'click': 3, 'bell': 2, 'pad': 1}
REL = {'bass': 10, 'thock': 8, 'brass': 14, 'marimba': 16, 'click': 4, 'bell': 24, 'pad': 30}

def m(name):
    N = {'C': 0, 'C#': 1, 'D': 2, 'D#': 3, 'Eb': 3, 'E': 4, 'F': 5, 'F#': 6, 'G': 7, 'G#': 8, 'Ab': 8, 'A': 9, 'Bb': 10, 'B': 11}
    return 12 * (int(name[-1]) + 1) + N[name[:-1]]

def decay_vols(n, start=2, every=2):
    return [min(15, start + i // every) for i in range(n)]

class Chip:
    """Collects notes, gives them to the 5 FM channels and 3 PSG tones + noise (stealing the least
    important when full), then writes a VGM with gen_music's Song."""
    def __init__(self, frames):
        self.frames = frames
        self.fm_notes = []
        self.att = [[15] * (frames + 64) for _ in range(4)]
        self.per = [[None] * (frames + 64) for _ in range(3)]
        self.busy = [0] * 3
        self.noise_ctl = [None] * (frames + 64)
        self.stolen = 0
    def fm(self, f, note, gate, patch, vel=1.0, tail=0.6, bend=None):
        self.fm_notes.append(dict(f=int(f), note=note, gate=max(1, int(gate)), patch=patch, vel=vel, bend=bend))
    def tone(self, f, note, vols):
        f = int(f)
        free = [c for c in range(3) if self.busy[c] <= f]
        c = free[0] if free else min(range(3), key=lambda c: self.busy[c])
        if not free: self.stolen += 1
        n = max(1, min(1023, int(round(GM.PSG_CLK / (32 * GM.hz(note))))))
        for i, v in enumerate(vols):
            if f + i < len(self.att[c]):
                self.att[c][f + i] = v; self.per[c][f + i] = n
        if f + len(vols) < len(self.att[c]):
            self.att[c][f + len(vols)] = 15
        self.busy[c] = f + len(vols)
    def noise(self, f, vols, rate=2, white=True):
        f = int(f)
        for i, v in enumerate(vols):
            if f + i < len(self.att[3]):
                if self.att[3][f + i] == 15 or v < self.att[3][f + i]:
                    self.att[3][f + i] = v; self.noise_ctl[f + i] = (rate, white)
    def write(self, path):
        song = GM.Song([1], (self.frames + 15) // 16 + 1)
        # FM: allocate
        chans = [[] for _ in range(5)]
        end = [-1] * 5                  # release over
        gend = [-1] * 5                 # key released
        for n in sorted(self.fm_notes, key=lambda n: (n['f'], -PRIO[n['patch']])):
            f = n['f']
            free = [c for c in range(5) if end[c] <= f]
            tails = [c for c in range(5) if gend[c] <= f]
            if free:
                same = [c for c in free if chans[c] and chans[c][-1]['patch'] == n['patch']]
                c = (same or free)[0]
            elif tails:                 # cut a note that is only ringing out
                c = min(tails, key=lambda c: gend[c])
            else:
                c = min(range(5), key=lambda c: (PRIO[chans[c][-1]['patch']], chans[c][-1]['f']))
                if PRIO[chans[c][-1]['patch']] > PRIO[n['patch']]:
                    self.stolen += 1; continue
                self.stolen += 1
            chans[c].append(n)
            gend[c] = f + n['gate']
            end[c] = gend[c] + REL[n['patch']]
        loaded = [None] * 5
        for c in range(5):
            ns = chans[c]
            for i, n in enumerate(ns):
                f0 = n['f']
                f1 = f0 + n['gate']
                if i + 1 < len(ns): f1 = min(f1, ns[i + 1]['f'])
                f1 = max(f1, f0 + 2)
                name = 'spl_' + n['patch']
                if loaded[c] != name:
                    song.patch(f0, c, name); loaded[c] = name
                song.fm_note(c, f0, f1 - f0, n['note'], n['vel'])
                if n['bend']:
                    for k, b in enumerate(n['bend'][1:], 1):
                        if f0 + k >= f1: break
                        fq = GM.hz(n['note']) * b
                        blk = 0
                        while blk < 7 and fq * 2 ** (21 - blk) / GM.YM_FS >= 2048: blk += 1
                        fn = int(round(fq * 2 ** (21 - blk) / GM.YM_FS))
                        song.ym(f0 + k, c, 0xA4, (blk << 3) | (fn >> 8), 3)
                        song.ym(f0 + k, c, 0xA0, fn & 255, 3)
        # PSG: changes only
        last_att = [15] * 4; last_per = [None] * 3; last_ctl = None
        for f in range(self.frames + 63):
            for c in range(3):
                p = self.per[c][f]
                if p is not None and p != last_per[c]:
                    song.at(f, [0x50, 0x80 | (c << 5) | (p & 15)], 3); song.at(f, [0x50, (p >> 4) & 63], 3)
                    last_per[c] = p
            ctl = self.noise_ctl[f]
            if ctl is not None and ctl != last_ctl:
                rate, white = ctl
                song.at(f, [0x50, 0xE0 | (4 if white else 0) | rate], 3); last_ctl = ctl
            for c in range(4):
                a = self.att[c][f]
                if a != last_att[c]:
                    song.at(f, [0x50, 0x90 | (c << 5) | a], 4); last_att[c] = a
        # VGM out (Song.write sets up a PCM drum stream; this jingle has none, so it is written here)
        import struct
        total = self.frames + 2
        init = bytearray([0x52, 0x22, 0x0B, 0x52, 0x27, 0x00])        # LFO on (pad vibrato), normal ch 3 mode
        for ch in range(4): init += bytes([0x50, 0x90 | (ch << 5) | 15])
        body = bytearray()
        for fr in range(total):
            for _, d in sorted(song.ev.get(fr, []), key=lambda e: e[0]): body += d
            body += b'\x62'
        body += b'\x66'
        data = init + body
        h = bytearray(0x100)
        h[0:4] = b'Vgm '
        struct.pack_into('<I', h, 0x04, 0x100 + len(data) - 4)
        struct.pack_into('<I', h, 0x08, 0x161)
        struct.pack_into('<I', h, 0x0C, GM.PSG_CLK)
        struct.pack_into('<I', h, 0x18, total * GM.SPF)
        struct.pack_into('<I', h, 0x24, 60)
        struct.pack_into('<H', h, 0x28, 0x0009); h[0x2A] = 16
        struct.pack_into('<I', h, 0x2C, GM.YM_CLK)
        struct.pack_into('<I', h, 0x34, 0x100 - 0x34)
        with open(path, 'wb') as f: f.write(h + data)
        return sum(len(c) for c in chans), self.stolen

def jingle(T, mx):
    ev = T['ev']; rw = T['rw']; rw0 = ev['fw_end'] + 1
    rec = []
    def fm(f, n, g, p, v=1.0, bend=None, r=True):
        mx.fm(f, n, g, p, v, 0, bend)
        if r: rec.append((f, n))
    for f in [8, 15, 21, 29]:
        fm(f, m('C6'), 1, 'click', 0.5, r=False)
        mx.noise(f, [8, 10, 12, 14], rate=0)
    hum = [15] * 8 + [13] * 2 + [15] * 5 + [14] * 2 + [15] * 4 + [13] * 8 + [14] * 40
    mx.tone(0, m('A2'), hum + [15])
    for f in [64, 80]:
        mx.noise(f, [12, 11, 12, 13, 14], rate=1)
    for k, n in enumerate(['C3', 'C3', 'G2', 'G2']):
        fm(44 + k * 16, m(n), 12, 'bass', 0.55)
    mx.tone(96, m('G4'), [11, 10, 9, 9, 8, 8, 8, 8, 7, 7, 7, 7, 8, 9, 10, 12])
    mx.tone(96, m('D5'), [13, 12, 11, 11, 10, 10, 9, 9, 9, 9, 9, 9, 10, 11, 12, 14])
    s = ev['strike']
    fm(s, m('E3'), 3, 'thock', 1.0, bend=[1.5, 1.1, 1.0])
    mx.noise(s, decay_vols(5, 4, 1), rate=0)
    motif = [('G4', 'C3'), ('C5', 'A2'), ('E5', 'F2')]
    for i in range(1, 4):
        f = ev['cushion%d' % i]
        hi, lo = motif[i - 1]
        fm(f, m(hi), 10, 'brass', 0.75)
        fm(f, m(hi) - 5 if i != 2 else m(hi) - 4, 10, 'brass', 0.45, r=False)
        fm(f, m(lo), 12, 'bass', 1.0)
        mx.noise(f, [10, 12, 14], rate=1)
    h = ev['hit']
    fm(h, m('B6'), 2, 'click', 1.0)
    fm(h + 1, m('G2'), 12, 'bass', 0.9)
    p = ev['pocket']
    for k in range(6):
        mx.tone(h + 2 + k * 2, m('G5') - k * 2, decay_vols(3, 5, 1)); rec.append((h + 2 + k * 2, m('G5') - k * 2))
    fm(p, m('C2'), 8, 'thock', 0.9, bend=[1.3, 1.0, 0.85, 0.8])
    mx.noise(p, [6, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14], rate=2, white=False)
    sp, ld = ev['spit'], ev['land']
    sf = ld - sp
    for k in range(sf):
        mx.tone(sp + k, m('C4') + int(k * 24 / sf), [6 if k < sf - 4 else 9])
    fm(sp, m('C3'), 2, 'thock', 0.6, bend=[0.8, 1.0, 1.3])
    fm(ld, m('C2'), 6, 'thock', 1.0, bend=[1.4, 1.1, 1.0])
    for n in ['G4', 'C5', 'E5']:
        fm(ld, m(n), 40, 'brass', 0.58, r=(n == 'C5'))
    fm(ld + 6, m('D6'), 30, 'bell', 0.5, r=False)
    fm(ld, m('C3'), 40, 'bass', 1.0)
    up = ['C5', 'D5', 'E5', 'G5', 'A5', 'C6', 'E6', 'G6']
    for k in range(len(up)):
        f0 = ev['erupt%d' % k]; f1 = ev['rail_land%d' % k]
        mx.tone(f0, m('C5') + 2 * k, [10, 9, 9, 10, 11, 12, 13, 14])
        mx.noise(f0, [11, 12, 13, 14], rate=0)
        fm(f1, m(up[k]), 5, 'marimba', 0.85)
    pf = ev['erupt0']
    for k, n in enumerate(['F2', 'G2', 'A2', 'B2', 'C3']):
        fm(pf + k * 16, m(n), 12, 'bass', 0.9)
    w = ev['wave']
    for k in range(8):
        fm(w + k * 4, m(['G5', 'A5', 'C6', 'D6', 'E6', 'G6', 'A6', 'C7'][k]), 3, 'bell', 0.45)
    ec = w + 28
    for n in ['E4', 'G4', 'B4', 'D5']:
        fm(ec, m(n), 90, 'pad', 0.5, r=False)
    fm(ec, m('C2'), 90, 'bass', 1.0)
    for k in range(20):
        n = ['C6', 'G6', 'E6', 'C7'][k % 4]
        mx.tone(ec + 4 + k * 3, m(n), decay_vols(4, 7 + k // 4, 1))
    def back(fwd):
        for i, g in enumerate(rw):
            if g <= fwd: return rw0 + i
        return rw0 + len(rw)
    Lr = len(rw)
    whirr = [max(4, min(15, 9 + int(3 * math.sin(i * 0.9)) + (i * 6) // Lr)) for i in range(Lr)]
    mx.noise(rw0, whirr + [15], rate=1, white=True)
    mx.fm(rw0, m('G6'), 2, 'click', 0.8)
    mx.fm(rw0, m('C2'), 3, 'thock', 0.7, 0, [1.0, 0.8])
    used = set()
    for f, n in sorted(rec, key=lambda x: -x[0]):
        rf = back(f)
        if rf in used: continue
        used.add(rf)
        mx.tone(rf, min(n + 12, m('C7')), [8, 10, 12, 14])
    for f in [29, 21, 15, 8]:
        rf = back(f)
        mx.fm(rf, m('C6'), 1, 'click', 0.5)
        mx.noise(rf, [9, 11, 13, 14], rate=0)
    mx.tone(back(40), m('A2'), [14] * (back(8) - back(40)) + [15])

# ============================================================================== output
def c_u32(name, tiles):
    s = ['static const u32 %s[%d] = {' % (name, len(tiles) * 8)]
    for t in tiles: s.append('    ' + ','.join('0x%08X' % v for v in t) + ',')
    s.append('};'); return '\n'.join(s)
def c_arr(ty, name, vals, per=20, fmt='%d'):
    s = ['static const %s %s[%d] = {' % (ty, name, len(vals))]
    for i in range(0, len(vals), per): s.append('    ' + ','.join(fmt % v for v in vals[i:i + per]) + ',')
    s.append('};'); return '\n'.join(s)

def main():
    T = timeline()
    frames = T['frames']; ev = T['ev']; rw = T['rw']
    FW_END = ev['fw_end']; RW0 = FW_END + 1; TOTAL = RW0 + len(rw) + 40
    bg_tiles, bmap, lmap, cellw = build_planes()
    spr, ball, shadow, ring, vcr_t, shine, strips = build_sprites(T['u'])
    assert all(len(p) == 16 for p in (PAL0, PAL1, PAL2, PAL3)), 'every palette needs 16 entries'
    pal = [mdword(c) for c in PAL0 + PAL1 + PAL2 + PAL3]
    out = ['/* splash_art.h - GENERATED by tools/gen_splash.py (TSS Studios boot splash, "Trick Shot").',
           ' * Do not edit by hand. */', '#ifndef SPLASH_ART_H', '#define SPLASH_ART_H', '',
           '#define SPL_BG_TILES   %d' % len(bg_tiles), '#define SPL_SPR_TILES  %d' % len(spr),
           '#define SPL_FW_END     %d     /* last forward frame */' % FW_END,
           '#define SPL_RW_LEN     %d     /* rewind frames, then 40 of black */' % len(rw),
           '#define SPL_TOTAL      %d     /* frames from the first to the last (the title follows) */' % TOTAL,
           '#define SPL_STICK_N    %d' % len(strips),
           '#define SPL_P0_X       %d' % round(T['p0'][0]), '#define SPL_P0_Y       %d' % round(T['p0'][1]),
           '#define SPL_LOGO_X     %d' % LX, '#define SPL_LOGO_Y     %d' % LY, '#define SPL_O_X        %d' % round(O_C[0] - 0.5),
           '#define SPL_O_Y        %d' % round(O_C[1] - 0.5),
           '#define SPL_RING_T0    %d' % ring[0], '#define SPL_RING_T1    %d' % ring[1], '#define SPL_VCR_T      %d' % vcr_t,
           '#define SPL_SHINE_T0   %d' % shine[0], '#define SPL_SHINE_T1   %d' % shine[1], '',
           '/* palettes 0-3 (MD words); which slots dim with the table: felt rate or wood rate */',
           c_arr('u16', 'spl_pal', pal, 16, '0x%04X'),
           c_arr('u8', 'spl_dim_felt', [p * 16 + i for p, i in DIM_FELT]),
           c_arr('u8', 'spl_dim_wood', [p * 16 + i for p, i in DIM_WOOD]), '',
           '/* the shine is drawn only on the letters: 1 bit per pixel (MSB first) of the name, rows SPL_LOGO_Y..+39,',
           ' * columns from SPL_LOGO_X, SPL_MASK_W bytes a row - 1 where a letter face is (not the felt or the shadow) */',
           '#define SPL_MASK_W     %d' % MASK_W,
           c_arr('u8', 'spl_shine_mask', shine_mask(), MASK_W, '0x%02X'), '',
           '/* BG_A: the table, and the name + PRESENTS composited over the felt (0 = no logo tile).',
           ' * Map words carry the palette in bits 13-14; the tile index is from SPL tile base. */',
           c_u32('spl_bg_tiles', bg_tiles), c_arr('u16', 'spl_bg_map', bmap, 20, '0x%04X'),
           c_arr('u16', 'spl_logo_map', lmap, 20, '0x%04X'),
           '/* per cell: 0-2 the word that lights it, 0x10+n PRESENTS letter n, 0xFF none */',
           c_arr('u8', 'spl_cell_word', cellw, 40, '0x%02X'), '',
           '/* sprites (tile offsets from the sprite tile base, column-major multi-tile sprites) */',
           c_u32('spl_spr_tiles', spr)]
    bt = []
    for bid in range(EIGHT_ID + 1):
        for rad in range(12):
            t = ball.get((bid, rad))
            bt.append(0xFFFF if t is None else (t[0] | (t[1] << 12)))
    out.append('/* [id 0 cue, 1-8 the PRESENTS balls, 9 the 8-ball][radius 0-11]: tile | size (2 = 16x16, 3 = 24x24) << 12, 0xFFFF none */')
    out.append(c_arr('u16', 'spl_ball_spr', bt, 12, '0x%04X'))
    out.append('/* ball shadows (shadow operator) by half-width 5..16 px: tile | (w tiles - 1) << 12 | (h tiles - 1) << 14 */')
    out.append(c_arr('u16', 'spl_shadow_spr', [t | ((w - 1) << 12) | ((h - 1) << 14) for t, w, h in shadow], 12, '0x%04X'))
    out.append('typedef struct { s16 dx, dy; u16 w, tile; } SplStrip;   /* cue stick strip: offset from the tip, width in tiles */')
    out.append('static const SplStrip spl_stick[%d] = {' % len(strips))
    for (xa, yb, wt, t) in strips: out.append('    { %d, %d, %d, %d },' % (xa, yb, wt, t))
    out.append('};')
    ux, uy = T['u']
    out.append('#define SPL_STICK_UX256 %d   /* cue direction * 256 (tip moves back along it with the pull) */' % round(ux * 256))
    out.append('#define SPL_STICK_UY256 %d' % round(uy * 256))
    out.append('')
    out.append('typedef struct { s16 x, y; u8 z, r; } SplBall;          /* centre, height, radius (0 = hidden) */')
    out.append('#define SPL_BALLS %d             /* 0 cue, 1-8 the PRESENTS balls, 9 the 8-ball */' % (EIGHT_ID + 1))
    out.append('typedef struct {')
    out.append('    SplBall ball[SPL_BALLS];')
    out.append('    u8 lamp, dim;           /* 0-7 */')
    out.append('    u8 words;               /* bits 0-2 lit words, 3 the o ring, 4 its phase */')
    out.append('    u8 presents;            /* PRESENTS letters shown */')
    out.append('    s8 stick;               /* cue pull-back in px, 127 = no cue */')
    out.append('    s8 pad;')
    out.append('    s16 shine;              /* shine band x from the logo left, -999 = none */')
    out.append('} SplFrame;')
    out.append('static const SplFrame spl_frame[%d] = {' % len(frames))
    for fr in frames:
        bl = [fr['cue']] + fr['parade'] + [fr['eight']]
        bs = ','.join('{%d,%d,%d,%d}' % (round(b[0]), round(b[1]), min(255, round(b[2])), b[3]) for b in bl)
        out.append('    {{%s},%d,%d,%d,%d,%d,0,%d},' % (bs, fr['lamp'], fr['dim'], fr['words'], fr['presents'], fr['stick'], fr['shine']))
    out.append('};')
    out.append('/* rewind: the forward frame shown on each rewind frame */')
    out.append(c_arr('u16', 'spl_rewind', rw))
    out.append('')
    out.append('#endif')
    with open(os.path.join(ROOT, 'res', 'splash_art.h'), 'w') as f:
        f.write('\n'.join(out) + '\n')
    chip = Chip(TOTAL)
    jingle(T, chip)
    used, stolen = chip.write(os.path.join(ROOT, 'res', 'music', 'splash.vgm'))
    print('splash: %d frames (%.1f s), %d BG tiles, %d sprite tiles, %d stick strips; jingle %d FM notes, %d voice steals'
          % (TOTAL, TOTAL / 60, len(bg_tiles), len(spr), len(strips), used, stolen))

if __name__ == '__main__':
    main()
