#!/usr/bin/env python3
"""Procedurally generate Neo-Pool Mega Drive graphics as indexed PNGs for rescomp.

No original Neo Geo art was used: everything here is drawn from the table geometry in
src/physics.h (1 table unit = 1 screen pixel, as on the Neo Geo), so pockets, cushion noses,
baulk line and black spot line up exactly with the physics.

Outputs (res/):
  table.png  320x224, PAL0 - full-screen backdrop: felt, cushions, wood rails, pockets, sights, the carpet
                     round the table and the HUD panels' trim. The panels' insides are left transparent
                     (index 0) so text on BG_B shows through on the backdrop colour (PAL0 slot 0).
  balls.png  PAL1 ball tiles (8x8 each) + pot-shrink frames + 16x16 spin-indicator cue ball.
  balls_us.png  the same for the numbered US balls (every mode but English 8-ball), its own PAL1.
  fx.png     PAL3 sprite tiles using the shadow (15) / highlight (14) operators.
  hud.png    PAL2 power bar tiles (bevelled capsule, dithered green -> red fill).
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
FRAME_RC = 11.0                      # radius of the wooden frame's outer corners

# ---------------------------------------------------------------- PAL0: table
P0 = [md(0,0,1),                      # 0 transparent; also the backdrop = the HUD panels' colour (CARPET_STYLE)
      md(0,2,1), md(0,3,1), md(0,4,1), md(1,4,2),   # 1-4 felt, dark -> light
      md(0,0,2), md(1,1,3), md(2,6,3),              # 5, 6 carpet (set by CARPET_STYLE), 7 nose / markings
      md(1,0,0), md(2,1,0), md(3,1,0), md(5,3,1),   # 8-11 wood dark -> highlight
      md(0,0,0), md(2,2,2),                         # 12 pocket, 13 pocket leather rim
      md(7,7,5), md(0,7,6)]                         # 14 ivory sights, 15 trim / HUD labels (CARPET_STYLE)
# The cushion back and body use felt indices 1 and 2 (they used to have their own copies of those colours in
# slots 5 and 6, now the carpet's). HUD labels drawn in PAL0 come out in slot 15's colour.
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
    j = JAW
    top_l = [(CN, 0), (SIDE_LO, 0), (SIDE_LO + j, -c), (CN - c, -c)]
    top_r = [(SIDE_HI, 0), (TW - CN, 0), (TW - CN + c, -c), (SIDE_HI - j, -c)]
    polys = [top_l, top_r]
    polys += [[(x, TH - y) for (x, y) in p] for p in (top_l, top_r)]          # bottom (mirror)
    head = [(0, CN), (0, TH - CN), (-c, TH - CN + c), (-c, CN - c)]
    polys += [head, [(TW - x, y) for (x, y) in head]]
    return polys

# Pocket drop holes: round, each circle passing through its pocket's two cushion noses, cutting the
# cushion ends and bulging a couple of pixels into the bed past the mouth line, as a pocket looks from
# above. (physics.c still drops a ball when its centre crosses the mouth line, the line joining the noses;
# a ball sitting on the visible lip covers it.) (centre x, centre y, radius)
POCKET_R_CORNER, POCKET_R_SIDE = 7.0, 6.5
def _pockets():
    # corner: centre (t, t) on the diagonal with (CN - t)^2 + t^2 = R^2
    R = POCKET_R_CORNER
    t = (2 * CN - math.sqrt(4 * CN * CN - 8 * (CN * CN - R * R))) / 4
    # side: centre (TW / 2, -c) with c^2 + (MOUTH / 2)^2 = R^2
    c = math.sqrt(POCKET_R_SIDE ** 2 - (MOUTH / 2) ** 2)
    return [(t, t, R), (TW - t, t, R), (t, TH - t, R), (TW - t, TH - t, R),
            (TW / 2, -c, POCKET_R_SIDE), (TW / 2, TH + c, POCKET_R_SIDE)]
POCKETS = _pockets()
JAW = 1.2         # side-pocket jaw: the cushion end narrows the throat this much going back

def seg_dist(px_, py_, a, b):
    ax, ay = a; bx, by = b
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((px_ - ax) * dx + (py_ - ay) * dy) / (dx * dx + dy * dy)))
    return math.hypot(px_ - ax - t * dx, py_ - ay - t * dy)

def cushion_col(x, y, p):
    """cushion shading: a lit nose along the playing face and round onto each jaw facing, the body, and a
    dark back strip against the rail"""
    n = len(p)
    face = facing = back = 99.0
    for i in range(n):
        a, b = p[i], p[(i + 1) % n]
        d = seg_dist(x, y, a, b)
        on_face = (a[1] == b[1] and a[1] in (0, TH)) or (a[0] == b[0] and a[0] in (0, TW))
        on_back = (a[1] == b[1] and a[1] in (-CUSH, TH + CUSH)) or (a[0] == b[0] and a[0] in (-CUSH, TW + CUSH))
        if on_face: face = min(face, d)
        elif on_back: back = min(back, d)
        else: facing = min(facing, d)
    if face < 1.0 or facing < 0.8: return 7
    if back < 1.2: return 1
    return 2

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
                cx = min(max(x, ox0 + FRAME_RC), ox1 - FRAME_RC); cy = min(max(y, oy0 + FRAME_RC), oy1 - FRAME_RC)
                if (x - cx) ** 2 + (y - cy) ** 2 <= FRAME_RC * FRAME_RC:
                    col = -1
            if col == -1:
                # wood: grain along the rail; the edge distance follows the rounded corners
                if x != cx and y != cy: edge_d = FRAME_RC - math.hypot(x - cx, y - cy)
                else: edge_d = min(x - ox0, ox1 - x, y - oy0, oy1 - y)
                horiz = (y < -CUSH or y >= TH + CUSH) and -CUSH <= x < TW + CUSH
                g = grain_rows[sy] if horiz or not (x < -CUSH or x >= TW + CUSH) else grain_cols[sx]
                n = g * 0.7 + rnd.random() * 0.3
                col = 9 if n < 0.45 else 10
                if edge_d < 1.0: col = 8
                elif edge_d < 2.0: col = 11 if ((x - cx) + (y - cy) < 0 if (x != cx and y != cy) else (y - oy0 < 2.0 or x - ox0 < 2.0)) else 9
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
            # pockets: the round drop hole, a leather rim where it is cut into the rail, and a dark lip of
            # cloth where it meets the bed
            for (pcx, pcy, pr) in POCKETS:
                d2 = (x - pcx) ** 2 + (y - pcy) ** 2
                if d2 <= pr * pr: col = 12
                elif d2 <= (pr + 1.2) ** 2 and col not in (0, 12):
                    col = 1 if (0 <= x < TW and 0 <= y < TH) else 13
            # cushions over the rail; the round hole cuts their ends (physics.c's jaws are only the nose
            # points, which lie on the hole's edge), with the lit nose colour running round the cut
            for p in polys:
                if point_in_poly(x, y, p):
                    col = cushion_col(x, y, p)
                    for (pcx, pcy, pr) in POCKETS:
                        d = math.hypot(x - pcx, y - pcy)
                        if d <= pr: col = 12
                        elif d <= pr + 0.9: col = 7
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
    carpet_and_panels(px, W, H)
    save(px, W, H, P0, 'table.png')

# ---------------------------------------------------------------- carpet and HUD panels (around the table)
# Everything outside the table frame used to be transparent (backdrop). Now:
#   * the HUD panels: top rows 0-2 (y < 24) and bottom rows 25-27 (y >= 200) stay transparent, so the HUD
#     on BG_B shows through on the backdrop colour (PAL0 slot 0, the panel colour); each has a 4 px trim on
#     its table side with rounded corners and studs, and a dotted divider above the help line (y 216) and
#     under the players (y 16). Text glyphs leave their cell's top and bottom pixel rows blank and the ball
#     icons stay inside rows 1-6, so the trim and dividers never cover any HUD ink.
#   * the rest is carpet, repeating every 16 px on the tile grid (so it costs only a handful of tiles), with
#     the table's shadow falling on it to the lower right.
# Two looks (CARPET_STYLE): 'argyle' matches the title and menus (navy argyle, cyan neon trim, gold gems);
# 'hall' is a pool-hall carpet (burgundy, dark lattice, brass studs, brass trim).
# Palette slots used: 5, 6 (freed: the cushion back and body now use felt indices 1 and 2, the same colours)
# and 15 (unused before), plus existing table colours.
CARPET_STYLE = 'argyle'
STYLES = {
    'argyle': dict(pal={0: md(0,0,1), 5: md(0,0,2), 6: md(1,1,3), 15: md(0,7,6)},
                   trim=[12, 15, 15, 6], stud=(11, 14), divider=6, studs='ends'),
    'hall':   dict(pal={0: md(1,1,2), 5: md(3,0,1), 6: md(6,5,2), 15: md(7,7,4)},
                   trim=[12, 11, 6, 11], stud=(11, 15), divider=11, studs='sights'),
}
PANEL_TOP_EDGE, PANEL_BOT_EDGE, PANEL_R = 27, 196, 4      # outermost trim rows; corner radius
DIVIDERS = (16, 216)

def carpet_px(x, y, style):
    u, v = x & 15, y & 15
    if style == 'argyle':
        if (u, v) in ((7, 7), (8, 7), (7, 8), (8, 8)): return 15 if ((x >> 4) + (y >> 4)) & 1 else 14
        on_line = (u + v) % 16 == 0 or (u - v) % 16 == 0
        if on_line and (u & 2) == 0: return 6               # dashed diagonals
        return 5
    if abs(u - 8) + abs(v - 8) <= 2:                       # brass stud where the lattice crosses
        dd = abs(u - 8) + abs(v - 8)
        return 15 if dd == 0 else 6 if dd == 1 else 9
    if (u + v) % 16 == 0 or (u - v) % 16 == 0:             # lattice
        return 3 if (u, v) == (0, 0) else 8
    if ((u + 2 * v) % 4 == 0) and ((u ^ v) & 1): return 10 # pile sheen
    return 5

SHADOW = {'argyle': {5: 12, 6: 5, 14: 6, 15: 6},
          'hall': {5: 8, 10: 9, 9: 8, 6: 11, 11: 9, 15: 11, 3: 1, 8: 12}}

def panel_d(x, y, W):
    """inward distance from a panel's table-side trim edge, or None outside both panels"""
    for top in (True, False):
        e = PANEL_TOP_EDGE if top else PANEL_BOT_EDGE
        d = (e - y) if top else (y - e)                    # >= 0 inside the panel
        cy = e - PANEL_R + 1 if top else e + PANEL_R       # corner circle centre (pixel edges)
        for cx in (PANEL_R, W - PANEL_R):
            px_c, py_c = x + 0.5, y + 0.5
            in_corner = (px_c < cx if cx < W / 2 else px_c > cx) and (py_c > cy if top else py_c < cy)
            if in_corner: d = PANEL_R - math.hypot(px_c - cx, py_c - cy)
        if d >= 0: return d
    return None

def in_frame(x, y, x0, y0, x1, y1):
    """inside the wooden frame's rounded rectangle (screen coordinates)"""
    if not (x0 <= x < x1 and y0 <= y < y1): return False
    cx = min(max(x, x0 + FRAME_RC), x1 - FRAME_RC); cy = min(max(y, y0 + FRAME_RC), y1 - FRAME_RC)
    return (x - cx) ** 2 + (y - cy) ** 2 <= FRAME_RC * FRAME_RC

def carpet_and_panels(px, W, H):
    st = STYLES[CARPET_STYLE]
    for k, c in st['pal'].items(): P0[k] = c
    trim = st['trim']
    fx0, fy0 = OX - CUSH - RAIL, OY - CUSH - RAIL            # table frame on screen
    fx1, fy1 = OX + TW + CUSH + RAIL, OY + TH + CUSH + RAIL
    studs = [9, W // 2, W - 10]                             # gems at the ends and the middle...
    if st['studs'] == 'sights': studs += [int(OX + TW * k / 8) for k in (1, 2, 3, 5, 6, 7)]   # ...rivets by the sights
    for y in range(H):
        for x in range(W):
            i = y * W + x
            if px[i] != 0: continue                       # the table itself
            d = panel_d(x, y, W)
            if d is not None:
                if d >= len(trim):                        # panel inside: transparent, but for the dividers
                    if y in DIVIDERS and 8 <= x < W - 8 and (x & 1) == 0: px[i] = st['divider']
                    continue
                c = trim[int(d)]
                band_y = 25 if y < H // 2 else 198        # the trim's middle
                px[i] = c
                continue
            c = carpet_px(x, y, CARPET_STYLE)
            # the table's shadow: the frame shifted 3 px down-right
            if in_frame(x - 3 + 0.5, y - 3 + 0.5, fx0, fy0, fx1, fy1): c = SHADOW[CARPET_STYLE].get(c, c)
            px[i] = c
    for band_y in (25, 198):                                # the trims' middle rows
        for sx in studs:
            big = sx in (9, W // 2, W - 10)
            r = 2 if big else 1
            for y in range(band_y - r, band_y + r + 1):
                for x in range(sx - r, sx + r + 1):
                    dd = abs(x - sx) + abs(y - band_y)
                    if dd > r: continue
                    c = st['stud'][1] if (x, y) == (sx - (1 if big else 0), band_y - (1 if big else 0)) else \
                        9 if dd == r and big else st['stud'][0]
                    px[y * W + x] = c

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

def render_us(size, cx, cy, r, num, spec=True, pole=(0.0, 1.0, 0.0)):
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
                        if abs(nx * pole[0] + ny * pole[1] + nz * pole[2]) < 0.42: band += 1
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

# ---------------------------------------------------------------- PAL1 (numbered): striped-ball roll frames
# balls_roll.png: for each stripe 9..15, 4 travel axes x 16 roll phases (8x8 tiles, PU palette), in the
# order  tile = ((stripe - 9) * ROLL_AXES + axis) * ROLL_PHASES + phase.
# Axes (screen, y down): 0 = along x, 1 = down-right diagonal, 2 = along y, 3 = down-left diagonal.
# The ball rolls forward about the horizontal axis a at right angles to the travel direction u (z points
# at the viewer). The band's pole is tilted ROLL_TILT off the travel direction towards a, as on a real
# table where a stripe is hardly ever lined up exactly: pole(t) = cos(T)(u cos t - z sin t) + sin(T) a.
# Untilted, the band would run round the rim halfway through each turn and the ball would look like the
# cue ball; tilted, it always crosses the visible face. One turn (2 pi x radius = 20.6 px of rolling)
# is 16 phases. main.c copies the right tile into VRAM per ball as it rolls.
ROLL_AXES, ROLL_PHASES, ROLL_TILT = 4, 16, math.radians(50)
def gen_balls_roll():
    tiles = []
    s2 = math.sqrt(0.5)
    axes = [(1.0, 0.0), (s2, s2), (0.0, 1.0), (-s2, s2)]
    ct, st = math.cos(ROLL_TILT), math.sin(ROLL_TILT)
    for num in range(9, 16):
        for ux, uy in axes:
            ax, ay = -uy, ux                                  # in-plane, at right angles to travel
            for ph in range(ROLL_PHASES):
                t = 2 * math.pi * ph / ROLL_PHASES
                pole = (ct * ux * math.cos(t) + st * ax, ct * uy * math.cos(t) + st * ay, -ct * math.sin(t))
                tiles.append(render_us(8, 4.0, 4.0, BALL_R, num, pole=pole))
    n = len(tiles)
    px = [0] * (n * 8 * 8)
    for t, tile in enumerate(tiles):
        for y in range(8):
            for x in range(8):
                px[y * n * 8 + t * 8 + x] = tile[y * 8 + x]
    save(px, n * 8, 8, PU, 'balls_roll.png')
    return tiles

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
P2 = [md(0,0,0), md(2,2,4), md(0,0,0),                      # 0, 1 bar rim, 2 empty well
      md(0,6,0), md(2,7,0), md(4,7,0), md(6,7,0), md(7,6,0), md(7,4,0), md(7,2,0), md(7,0,0),   # 3-10 fill
      md(1,1,3), md(4,4,6), md(7,7,6), md(5,5,6), md(7,7,7)]   # 11 ticks, 12 lit rim bevel, 13 gloss, 15 = white text

# Cue-lift icon: a side view of the cue ball on the cloth with the cue behind it, raised one notch per
# level (main.c's elev, 0..CURL_LEVELS), and a dotted level line from the tip so the angle reads at a
# glance. 32x16 = 4x2 tiles per level, appended to hud.png after the power bar (tile 68 + level * 8 +
# row * 4 + col). PAL2 colours: ball 12/14/15 with a 1 outline, cloth 3, cue tip 11, ferrule 15,
# shaft 8 with a 7 top edge, butt 10, level line 12.
CUE_LEVELS = 4
CUE_ANGLES = [0, 7, 14, 21, 28]          # degrees drawn for each level (a picture, not the physics angle)
def cue_lift_frame(level):
    W, H, ss = 32, 16, 4
    bx, by, br = 25.0, 10.6, 4.9
    ang = math.radians(CUE_ANGLES[level])
    ux, uy = -math.cos(ang), -math.sin(ang)      # from the tip back along the cue (left, up)
    nx, ny = -uy, ux                              # across the cue (towards its underside)
    # the tip touches the ball's back, a little above centre as the cue rises
    tx = bx - br * math.cos(ang * 0.6) - 0.3; ty = by - br * math.sin(ang * 0.6) * 0.8
    out = [0] * (W * H)
    for py in range(H):
        for px_ in range(W):
            votes = {}
            for sy in range(ss):
                for sx in range(ss):
                    x = px_ + (sx + 0.5) / ss; y = py + (sy + 0.5) / ss
                    c = 0
                    if y >= 15.0 and x >= 13.0: c = 3                     # cloth
                    dxb, dyb = x - bx, y - by
                    d = math.hypot(dxb, dyb)
                    if d <= br:
                        if d > br - 0.8: c = 1
                        else:
                            l = (-dxb * 0.55 - dyb * 0.7) / br            # lit from the upper left
                            c = 15 if l > 0.25 else 14 if l > -0.55 else 12
                    # the cue: along u from the tip, length 23, radius 0.9 -> 1.5
                    t = (x - tx) * ux + (y - ty) * uy
                    o = (x - tx) * nx + (y - ty) * ny
                    if 0 <= t <= 23:
                        rad = 0.9 + 0.6 * t / 23
                        if abs(o) <= rad:
                            c = 11 if t < 1.2 else 15 if t < 3.0 else 10 if t > 17 else (7 if o < -rad * 0.35 else 8)
                    # dotted level line from the tip, only when the cue is raised
                    if level and c == 0 and abs(y - ty) < 0.5 and tx - 15 < x < tx - 1 and int(x) % 2 == 0: c = 12
                    votes[c] = votes.get(c, 0) + 1
            best = max(votes, key=lambda k: (votes[k] if k else votes[k] * 0.9))
            if votes.get(best, 0) * 3 >= ss * ss or best == 0: out[py * W + px_] = best if votes[best] * 2 >= ss * ss or best != 0 else 0
    return out

def cue_lift_tiles():
    tiles = []
    for lv in range(CUE_LEVELS + 1):
        f = cue_lift_frame(lv)
        for ty in range(2):
            for tx in range(4):
                tiles.append([f[(ty * 8 + y) * 32 + tx * 8 + x] for y in range(8) for x in range(8)])
    return tiles

def gen_hud():
    # 0 blank, 1 empty cell, then for each of the 8 cells k (green -> red) the cell filled w = 1..8 px:
    # 2 + k*8 + w-1; 66, 67 the empty end cells. The cells join into one 64 px capsule (one pixel per power
    # step): a dark rim with a lit lower bevel, a recessed well with a tick between cells, and the fill a smooth
    # dithered green -> yellow -> red sweep with a glossy top row and a shaded bottom row. The ends are
    # rounded and their outer column is rim, as before.
    def fill_col(g, y):
        t = g * 8.0 / 64.0
        base = int(t); frac = t - base
        c = 3 + min(7, base + (1 if frac > (BAYER[y & 3][g & 3] + 0.5) / 16.0 else 0))
        return c
    def cell(k, w):
        t = [0] * 64
        for y in range(8):
            for x in range(8):
                g = k * 8 + x
                end = (k == 0 and x == 0) or (k == 7 and x == 7)
                if y in (0, 7): v = 0
                elif end: v = 0 if y in (1, 6) else 1          # rounded cap
                elif y == 1: v = 1
                elif y == 6: v = 12
                elif x < w:                                     # filled
                    v = fill_col(g, y)
                    if y == 2: v = 13 if (g & 1) == 0 else v    # gloss
                    elif y == 5 and ((g + y) & 1): v = 2        # shade
                else:                                           # empty well
                    v = 1 if y == 2 else 2
                    if x == 0 and k != 0 and y in (3, 4): v = 11   # segment tick
                t[y * 8 + x] = v
        return t
    tiles = [[0] * 64, cell(-1, 0)] + [cell(k, w) for k in range(8) for w in range(1, 9)] + [cell(0, 0), cell(7, 0)]
    tiles += cue_lift_tiles()
    n = len(tiles)
    px = [0] * (n * 64)
    for t, tile in enumerate(tiles):
        for y in range(8):
            for x in range(8):
                px[y * n * 8 + t * 8 + x] = tile[y * 8 + x]
    save(px, n * 8, 8, P2, 'hud.png')
    return tiles

if __name__ == '__main__':
    gen_table(); gen_balls(); gen_balls_us(); gen_balls_roll(); gen_fx(); gen_hud()
