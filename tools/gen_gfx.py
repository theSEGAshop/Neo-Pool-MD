#!/usr/bin/env python3
"""Procedurally generate Neo-Pool Mega Drive graphics as indexed PNGs for rescomp.

No original Neo Geo art was used: everything here is drawn from the table geometry in
src/physics.h (1 table unit = 1 screen pixel, as on the Neo Geo), so pockets, cushion noses,
baulk line and black spot line up exactly with the physics.

Outputs (res/):
  table.png  320x224, PAL0 - full-screen backdrop: felt, cushions, wood rails, pockets, sights.
                     HUD areas are left transparent (index 0) so text on BG_B shows through.
  balls.png  PAL1 ball tiles (8x8 each) + pot-shrink frames + 16x16 spin-indicator cue ball.
  balls_us.png  the same for the numbered US balls (every mode but English 8-ball), its own PAL1.
  fx.png     PAL3 sprite tiles using the shadow (15) / highlight (14) operators.
  hud.png    PAL2 power bar tiles.
Run:  python3 tools/gen_gfx.py      (needs Pillow)
"""
import math, os, random
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
RES = os.path.join(HERE, '..', 'res')

def md(r, g, b):
    """MD colour from 3-bit levels (0..7) -> 8-bit RGB that rescomp maps back exactly."""
    lv = [0x00, 0x22, 0x44, 0x66, 0x88, 0xAA, 0xCC, 0xEE]
    return (lv[r], lv[g], lv[b])

def save(img_px, w, h, pal, name):
    im = Image.new('P', (w, h))
    flat = []
    for c in pal: flat += list(c)
    flat += [0] * (768 - len(flat))
    im.putpalette(flat)
    im.putdata(img_px)
    im.save(os.path.join(RES, name))
    print('wrote', name, w, 'x', h)

# ---------------------------------------------------------------- geometry (mirrors physics.h)
TW, TH = 256.0, 128.0
BALL_R = 3.28205
CUE_R = 3.07692
MOUTH = BALL_R * 2 * 8 / 5
CN = MOUTH * 0.70711                 # corner nose distance from the corner along each cushion
SIDE_LO, SIDE_HI = (TW - MOUTH) / 2, (TW + MOUTH) / 2
BAULK_X = TW / 5
SPOT_X = TW * 3 / 4
OX, OY = 32, 48                      # TABLE_LEFT / TABLE_TOP in main.c
CUSH = 5.0                           # cushion rubber width (drawn), table units
RAIL = 15.0                          # wood rail width beyond the cushion

# ---------------------------------------------------------------- PAL0: table
P0 = [md(0,0,1),                      # 0 transparent / backdrop
      md(0,2,1), md(0,3,1), md(0,4,1), md(1,4,2),   # 1-4 felt, dark -> light
      md(0,2,1), md(0,3,1), md(2,6,3),              # 5 cushion back, 6 cushion body, 7 nose / markings
      md(1,0,0), md(2,1,0), md(3,1,0), md(5,3,1),   # 8-11 wood dark -> highlight
      md(0,0,0), md(2,2,2),                         # 12 pocket, 13 pocket leather rim
      md(7,7,5), md(7,7,7)]                         # 14 ivory sights, 15 white
# palette slot 5 duplicates slot 1's colour on purpose (cushion back vs darkest felt) to keep roles separate
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]

def point_in_poly(x, y, poly):
    inside = False
    n = len(poly)
    for i in range(n):
        x0, y0 = poly[i]; x1, y1 = poly[(i + 1) % n]
        if (y0 > y) != (y1 > y):
            xi = x0 + (y - y0) * (x1 - x0) / (y1 - y0)
            if x < xi: inside = not inside
    return inside

def cushion_polys():
    c = CUSH
    j = 1.2      # side-pocket jaw: the cushion end narrows the throat slightly going back
    top_l = [(CN, 0), (SIDE_LO, 0), (SIDE_LO + j, -c), (CN - c, -c)]
    top_r = [(SIDE_HI, 0), (TW - CN, 0), (TW - CN + c, -c), (SIDE_HI - j, -c)]
    polys = [top_l, top_r]
    polys += [[(x, TH - y) for (x, y) in p] for p in (top_l, top_r)]          # bottom (mirror)
    head = [(0, CN), (0, TH - CN), (-c, TH - CN + c), (-c, CN - c)]
    polys += [head, [(TW - x, y) for (x, y) in head]]
    return polys

POCKETS = [(-1.0, -1.0, 7.0), (TW + 1.0, -1.0, 7.0), (-1.0, TH + 1.0, 7.0), (TW + 1.0, TH + 1.0, 7.0),
           (TW / 2, -5.0, 6.0), (TW / 2, TH + 5.0, 6.0)]

def gen_table():
    W, H = 320, 224
    px = [0] * (W * H)
    rnd = random.Random(1234)
    polys = cushion_polys()
    grain_rows = [rnd.random() for _ in range(H)]
    grain_cols = [rnd.random() for _ in range(W)]
    ox0, oy0 = -CUSH - RAIL, -CUSH - RAIL
    ox1, oy1 = TW + CUSH + RAIL, TH + CUSH + RAIL
    for sy in range(H):
        for sx in range(W):
            # table coords of the pixel centre
            x = sx + 0.5 - OX; y = sy + 0.5 - OY
            col = 0
            # outer frame with rounded corners
            if ox0 <= x < ox1 and oy0 <= y < oy1:
                rc = 6.0
                cx = min(max(x, ox0 + rc), ox1 - rc); cy = min(max(y, oy0 + rc), oy1 - rc)
                if (x - cx) ** 2 + (y - cy) ** 2 <= rc * rc:
                    col = -1
            if col == -1:
                # wood: grain along the rail
                edge_d = min(x - ox0, ox1 - x, y - oy0, oy1 - y)
                horiz = (y < -CUSH or y >= TH + CUSH) and -CUSH <= x < TW + CUSH
                g = grain_rows[sy] if horiz or not (x < -CUSH or x >= TW + CUSH) else grain_cols[sx]
                n = g * 0.7 + rnd.random() * 0.3
                col = 9 if n < 0.45 else 10
                if edge_d < 1.0: col = 8
                elif edge_d < 2.0: col = 11 if (y - oy0 < 2.0 or x - ox0 < 2.0) else 9
                # inner edge of the rail next to the cushion: dark lip
                inner = (-CUSH - 1 <= x < TW + CUSH + 1) and (-CUSH - 1 <= y < TH + CUSH + 1)
                if inner: col = 8
                # felt bed + cushion band
                if -CUSH <= x < TW + CUSH and -CUSH <= y < TH + CUSH:
                    col = 'felt'
            if col == 'felt':
                # lamp light: brighter in the middle of the table
                dx = (x - TW / 2) / (TW * 0.62); dy = (y - TH / 2) / (TH * 0.75)
                t = max(0.0, 1.0 - math.sqrt(dx * dx + dy * dy))   # 0 edge .. 1 centre
                lvl = 0.6 + t * 2.7                                 # shade 1..4 (felt indices)
                th = (BAYER[sy & 3][sx & 3] + 0.5) / 16.0
                base = int(lvl); frac = lvl - base
                col = 1 + min(3, base + (1 if frac > th else 0))
                # soft shadow cast on the bed by the cushions (just inside the noses)
                if 0 <= x < TW and 0 <= y < TH:
                    d = min(x, TW - x, y, TH - y)
                    if d < 1.0: col = 1
                    elif d < 2.0 and col > 2: col = 2
            # pockets: leather rim then hole (cut into rails and cushions)
            for (pcx, pcy, pr) in POCKETS:
                d2 = (x - pcx) ** 2 + (y - pcy) ** 2
                if d2 <= pr * pr: col = 12
                elif d2 <= (pr + 1.2) ** 2 and col not in (0,) and not (0 <= x < TW and 0 <= y < TH): col = 13
            # cushions over everything except the hole
            for p in polys:
                if point_in_poly(x, y, p):
                    # distance to the nose line (the edge on the playing side)
                    if -CUSH <= y < 0 or TH <= y < TH + CUSH:
                        dn = -y if y < 0 else y - TH
                    else:
                        dn = -x if x < 0 else x - TW
                    col = 7 if dn < 1.0 else (6 if dn < CUSH - 1.2 else 5)
            # markings
            if 0 <= y < TH and abs(x - BAULK_X) < 0.5: col = 7
            if (x - SPOT_X) ** 2 + (y - TH / 2) ** 2 <= 1.0: col = 7
            # diamond sights on the rails
            if col in (8, 9, 10, 11):
                sights = []
                for k in (1, 2, 3, 5, 6, 7):
                    sights += [(TW * k / 8, -CUSH - RAIL / 2), (TW * k / 8, TH + CUSH + RAIL / 2)]
                for k in (1, 2, 3):
                    sights += [(-CUSH - RAIL / 2, TH * k / 4), (TW + CUSH + RAIL / 2, TH * k / 4)]
                for (gx, gy) in sights:
                    if abs(x - gx) + abs(y - gy) <= 1.6: col = 14
            px[sy * W + sx] = col if isinstance(col, int) else 0
    save(px, W, H, P0, 'table.png')

# ---------------------------------------------------------------- PAL1: balls
P1 = [md(0,0,0),
      md(7,7,7),                                   # 1 white (cue highlight + specular)
      md(3,3,3), md(5,5,4), md(6,6,6),             # 2-4 cue dark, shade, body
      md(2,0,0), md(4,0,0), md(6,1,1), md(7,4,4),  # 5-8 red dark, shade, body, light
      md(3,2,0), md(5,4,0), md(7,6,1), md(7,7,4),  # 9-12 yellow
      md(0,0,0), md(1,1,1), md(3,3,3)]             # 13-15 black dark, body, light
SHADES = {'cue': [2, 3, 4, 1], 'red': [5, 6, 7, 8], 'yel': [9, 10, 11, 12], 'blk': [13, 14, 14, 15]}
L = (-0.45, -0.55, 0.70); ln = math.sqrt(sum(v * v for v in L)); L = tuple(v / ln for v in L)
Hh = (L[0], L[1], L[2] + 1); hn = math.sqrt(sum(v * v for v in Hh)); Hh = tuple(v / hn for v in Hh)

def render_ball(size, cx, cy, r, shades, spec=True):
    out = [0] * (size * size)
    ss = 6
    for py in range(size):
        for pxx in range(size):
            cov = 0; acc = 0.0; sp = 0
            for sy in range(ss):
                for sx in range(ss):
                    x = pxx + (sx + 0.5) / ss - cx; y = py + (sy + 0.5) / ss - cy
                    d2 = (x * x + y * y) / (r * r)
                    if d2 <= 1.0:
                        cov += 1
                        nz = math.sqrt(1 - d2); nx, ny = x / r, y / r
                        dif = max(0.0, nx * L[0] + ny * L[1] + nz * L[2])
                        acc += 0.2 + 0.8 * dif
                        if nx * Hh[0] + ny * Hh[1] + nz * Hh[2] > 0.975: sp += 1
            c = cov / (ss * ss)
            if c < 0.35: continue
            inten = acc / cov
            if c < 0.7: idx = shades[0]
            elif spec and sp * 3 >= cov: idx = 1
            elif inten < 0.45: idx = shades[0]
            elif inten < 0.68: idx = shades[1]
            elif inten < 0.9: idx = shades[2]
            else: idx = shades[3]
            out[py * size + pxx] = idx
    return out

def gen_balls():
    # row of 8x8 tiles: [0]=blank, 1 cue, 2 red, 3 yellow, 4 black,
    # 5-7 cue shrink, 8-10 red shrink, 11-13 yellow shrink, 14-16 black shrink,
    # 17 spin-dot (red), 18-21 16x16 spin-indicator cue ball (row-major 2x2)
    tiles = [[0] * 64]
    keys = ['cue', 'red', 'yel', 'blk']
    for k in keys:
        tiles.append(render_ball(8, 4.0, 4.0, CUE_R if k == 'cue' else BALL_R, SHADES[k]))
    for k in keys:
        for r in (2.6, 1.9, 1.2):
            tiles.append(render_ball(8, 4.0, 4.0, r, SHADES[k], spec=(r > 2)))
    dot = [0] * 64
    for (x, y) in ((3, 3), (4, 3), (3, 4), (4, 4)): dot[y * 8 + x] = 7
    for (x, y) in ((3, 2), (4, 2), (2, 3), (5, 3), (2, 4), (5, 4), (3, 5), (4, 5)): dot[y * 8 + x] = 5
    tiles.append(dot)
    big = render_ball(16, 8.0, 8.0, 7.6, SHADES['cue'])
    # faint cross-hair marking the centre of the cue ball
    for i in range(5, 11):
        if big[8 * 16 + i] in (3, 4, 1): big[8 * 16 + i] = 3
        if big[i * 16 + 8] in (3, 4, 1): big[i * 16 + 8] = 3
    for ty in range(2):
        for tx in range(2):
            tiles.append([big[(ty * 8 + y) * 16 + tx * 8 + x] for y in range(8) for x in range(8)])
    n = len(tiles)
    px = [0] * (n * 8 * 8)
    for t, tile in enumerate(tiles):
        for y in range(8):
            for x in range(8):
                px[y * n * 8 + t * 8 + x] = tile[y * 8 + x]
    save(px, n * 8, 8, P1, 'balls.png')


# ---------------------------------------------------------------- PAL1 (other modes): numbered US balls
# Same light model and tile layout idea as gen_balls(): solids 1-7, the black 8, stripes 9-15 (a colour
# band round the equator, white caps). At 6.5 px the numbers themselves cannot be drawn on the balls;
# the HUD prints them. Slots 1-4 are the cue ball's, identical to the English palette.
PU = [md(0,0,0),
      md(7,7,7),                                   # 1 white
      md(3,3,3), md(5,5,4), md(6,6,6),             # 2-4 cue dark, shade, body (as P1)
      md(0,0,0), md(1,1,1),                        # 5-6 black rim, black body / colour rim
      md(7,6,0), md(0,2,7), md(7,0,0), md(4,0,5),  # 7 yellow, 8 blue, 9 red, 10 purple
      md(7,3,0), md(0,4,1), md(4,1,0),             # 11 orange, 12 green, 13 maroon
      md(4,3,0), md(0,0,4)]                        # 14 yellow rim, 15 blue rim
US_COL = {1: (14, 7), 2: (15, 8), 3: (6, 9), 4: (6, 10), 5: (6, 11), 6: (6, 12), 7: (6, 13)}

def render_us(size, cx, cy, r, num, spec=True):
    out = [0] * (size * size)
    ss = 6
    for py in range(size):
        for pxx in range(size):
            cov = 0; acc = 0.0; sp = 0; band = 0
            for sy in range(ss):
                for sx in range(ss):
                    x = pxx + (sx + 0.5) / ss - cx; y = py + (sy + 0.5) / ss - cy
                    d2 = (x * x + y * y) / (r * r)
                    if d2 <= 1.0:
                        cov += 1
                        nz = math.sqrt(1 - d2); nx, ny = x / r, y / r
                        dif = max(0.0, nx * L[0] + ny * L[1] + nz * L[2])
                        acc += 0.2 + 0.8 * dif
                        if nx * Hh[0] + ny * Hh[1] + nz * Hh[2] > 0.975: sp += 1
                        if abs(ny) < 0.42: band += 1
            c = cov / (ss * ss)
            if c < 0.35: continue
            inten = acc / cov
            if num == 0: shades = [2, 3, 4, 1]
            elif num == 8: shades = [5, 6, 6, 2]
            else:
                rim, body = US_COL[num if num < 8 else num - 8]
                shades = [rim, body, body, body]
                if num > 8 and band * 2 < cov: shades = [2, 3, 4, 1] if c < 0.7 else [3, 3, 4, 1]   # stripe: white caps
                elif c >= 0.7 and not (spec and sp * 3 >= cov) and inten >= 0.3:
                    out[py * size + pxx] = body                        # colour: dark only at the very edge
                    continue
            if c < 0.7: idx = shades[0]
            elif spec and sp * 3 >= cov: idx = 1
            elif inten < 0.45: idx = shades[0]
            elif inten < 0.68: idx = shades[1]
            elif inten < 0.9: idx = shades[2]
            else: idx = shades[3]
            out[py * size + pxx] = idx
    return out

def gen_balls_us():
    # [0] blank, 1-16 balls 0..15 (cue first), 17-64 shrink frames (3 per ball), 65 spin dot, 66-69 big cue
    tiles = [[0] * 64]
    for n in range(16):
        tiles.append(render_us(8, 4.0, 4.0, CUE_R if n == 0 else BALL_R, n))
    for n in range(16):
        for r in (2.6, 1.9, 1.2):
            tiles.append(render_us(8, 4.0, 4.0, r, n, spec=(r > 2)))
    dot = [0] * 64
    for (x, y) in ((3, 3), (4, 3), (3, 4), (4, 4)): dot[y * 8 + x] = 9
    for (x, y) in ((3, 2), (4, 2), (2, 3), (5, 3), (2, 4), (5, 4), (3, 5), (4, 5)): dot[y * 8 + x] = 13
    tiles.append(dot)
    big = render_ball(16, 8.0, 8.0, 7.6, SHADES['cue'])
    for i in range(5, 11):
        if big[8 * 16 + i] in (3, 4, 1): big[8 * 16 + i] = 3
        if big[i * 16 + 8] in (3, 4, 1): big[i * 16 + 8] = 3
    for ty in range(2):
        for tx in range(2):
            tiles.append([big[(ty * 8 + y) * 16 + tx * 8 + x] for y in range(8) for x in range(8)])
    n = len(tiles)
    px = [0] * (n * 8 * 8)
    for t, tile in enumerate(tiles):
        for y in range(8):
            for x in range(8):
                px[y * n * 8 + t * 8 + x] = tile[y * 8 + x]
    save(px, n * 8, 8, PU, 'balls_us.png')

# ---------------------------------------------------------------- PAL3: shadow / highlight operators
P3 = [md(0,0,0)] + [md(0,0,0)] * 13 + [md(7,7,7), md(7,6,1)]   # 15 doubles as yellow HUD text on planes

def disc(cx, cy, r, val, size=8):
    t = [0] * (size * size)
    for y in range(size):
        for x in range(size):
            if (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 <= r * r: t[y * size + x] = val
    return t

def ring(cx, cy, r0, r1, val):
    t = [0] * 64
    for y in range(8):
        for x in range(8):
            d = math.sqrt((x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2)
            if r0 <= d <= r1: t[y * 8 + x] = val
    return t

def gen_fx():
    tiles = [[0] * 64,
             disc(4.6, 4.6, 3.3, 15),            # 1 ball shadow (shadow operator), 1.6 px down-right once placed
             disc(4.0, 4.0, 1.0, 14),            # 2 aim dot 2x2 (highlight operator)
             ring(4.0, 4.0, 2.6, 3.7, 14),       # 3 ghost ball outline (highlight)
             disc(4.0, 4.0, 0.75, 14),           # 4 small dot (object-ball path)
             ring(4.0, 4.0, 2.6, 3.7, 15)]       # 5 ring, shadow (invalid cue placement)
    n = len(tiles)
    px = [0] * (n * 64)
    for t, tile in enumerate(tiles):
        for y in range(8):
            for x in range(8):
                px[y * n * 8 + t * 8 + x] = tile[y * 8 + x]
    save(px, n * 8, 8, P3, 'fx.png')

# ---------------------------------------------------------------- PAL2: HUD
P2 = [md(0,0,0), md(2,2,3), md(1,1,1),
      md(0,6,0), md(2,7,0), md(4,7,0), md(6,7,0), md(7,6,0), md(7,4,0), md(7,2,0), md(7,0,0),
      md(4,4,5), md(0,0,0), md(0,0,0), md(5,5,6), md(7,7,7)]   # 15 = white text

def gen_hud():
    # 0 blank, 1 empty cell, then for each of the 8 cells k (green -> red) the cell filled w = 1..8 px:
    # 2 + k*8 + w-1. The cells join into one 64 px bar (one pixel per power step); outline rows 1 and 6,
    # end caps on the first cell's left and the last cell's right column.
    def cell(k, w):
        t = [0] * 64
        for y in range(8):
            for x in range(8):
                if y in (0, 7): v = 0
                elif y in (1, 6) or (k == 0 and x == 0) or (k == 7 and x == 7): v = 1
                else: v = (3 + k) if x < w else 2
                t[y * 8 + x] = v
        return t
    empty = cell(-1, 0)
    tiles = [[0] * 64, empty] + [cell(k, w) for k in range(8) for w in range(1, 9)] + [cell(0, 0), cell(7, 0)]   # 66, 67: empty end cells
    n = len(tiles)
    px = [0] * (n * 64)
    for t, tile in enumerate(tiles):
        for y in range(8):
            for x in range(8):
                px[y * n * 8 + t * 8 + x] = tile[y * 8 + x]
    save(px, n * 8, 8, P2, 'hud.png')

if __name__ == '__main__':
    gen_table(); gen_balls(); gen_balls_us(); gen_fx(); gen_hud()
