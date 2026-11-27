#!/usr/bin/env python3
"""gen_items.py - the rewards that neo-pool-md-link (adapter/web/neopool_link.html) gives the game.

Writes adapter/web/npl_items.js (the catalogue: every item's milestone and its data) and a preview picture
of each look in out/items/. The private theSEGAshop skin goes to out/items/thesegashop.npitem only (an
item file the link page can load; it is not in the catalogue).

Every item is built from the game's own art (res/table.png, tools/gen_gfx.py, tools/gen_cue.py), so it
fits the table exactly. Item data (src/items.h):

  TABLE / SKIN / CARPET  a "look" patch for the table screen:
      [ART_VERSION][ncol]{[palette index][MD colour hi][lo]}*ncol
      [ntiles]{32 bytes of 4-bit tile}*ntiles
      [ncells hi][lo]{[cell hi][lo][tile]}*ncells        cell = y * 40 + x on the table screen (BG_A)
    a TABLE recolours the cloth only; a SKIN recolours it and puts a picture on it; a CARPET recolours the
    carpet (and the HUD panels' trim, which share its colours) and redraws its pattern.
  CUE  [27 tiles x 32 bytes]: res/cue.png's layout (3 pieces x 9 angles), PAL2 colours.

Palette slots (PAL0, see gen_gfx.py): the cloth is 1, 2, 3, 4 (the lamp-lit middle) and 7 (cushion noses,
markings); the carpet 0 (also the HUD panels' backdrop), 5, 6, 15 (also the panel trim); fixed: 8-11 wood,
12 black, 13 grey, 14 cream. A skin's picture may use the cloth colours, wood, black, grey and cream.
"""
import base64, json, math, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from PIL import Image
import gen_gfx as G
import gen_cue as GC

ROOT = os.path.join(HERE, '..')
ART_VERSION = 1
W, H = 320, 224
md = G.md
T_TABLE, T_SKIN, T_CUE, T_CARPET = 1, 2, 3, 4

def mdword(c):                              # 8-bit RGB (md() levels) -> the VDP's 0x0BGR word
    lv = [0x00, 0x22, 0x44, 0x66, 0x88, 0xAA, 0xCC, 0xEE]
    r, g, b = (lv.index(v) for v in c)
    return (b << 9) | (g << 5) | (r << 1)

ORIG = list(Image.open(os.path.join(ROOT, 'res', 'table.png')).getdata())
PAL0 = [tuple(Image.open(os.path.join(ROOT, 'res', 'table.png')).getpalette()[i * 3:i * 3 + 3]) for i in range(16)]

# ---------------------------------------------------------------- where the carpet is
FX0, FY0 = G.OX - G.CUSH - G.RAIL, G.OY - G.CUSH - G.RAIL
FX1, FY1 = G.OX + G.TW + G.CUSH + G.RAIL, G.OY + G.TH + G.CUSH + G.RAIL
CARPET = [False] * (W * H)
SHADED = [False] * (W * H)
for y in range(H):
    for x in range(W):
        if G.in_frame(x + 0.5, y + 0.5, FX0, FY0, FX1, FY1): continue
        if G.panel_d(x, y, W) is not None: continue
        CARPET[y * W + x] = True
        SHADED[y * W + x] = G.in_frame(x - 3 + 0.5, y - 3 + 0.5, FX0, FY0, FX1, FY1)
# check: the argyle the game has comes out of the same mask
for i in range(W * H):
    if CARPET[i]:
        x, y = i % W, i // W
        c = G.carpet_px(x, y, 'argyle')
        if SHADED[i]: c = G.SHADOW['argyle'].get(c, c)
        assert c == ORIG[i], ('carpet mask', x, y, c, ORIG[i])
SHADOW = {5: 12, 6: 5, 15: 6, 14: 6, 12: 12}

# ---------------------------------------------------------------- patches
def tiles_of(px):
    return [[px[(ty * 8 + y) * W + tx * 8 + x] for y in range(8) for x in range(8)] for ty in range(28) for tx in range(40)]

ORIG_T = tiles_of(ORIG)

def patch(cols, px=None):
    """cols {index: md colour}; px the whole new screen (or None): the cells that differ become tiles"""
    out = [ART_VERSION, len(cols)]
    for k in sorted(cols):
        w = mdword(cols[k]); out += [k, w >> 8, w & 255]
    tiles, cells = [], []
    if px is not None:
        new_t = tiles_of(px)
        for c in range(40 * 28):
            if new_t[c] == ORIG_T[c]: continue
            t = new_t[c]
            if t not in tiles: tiles.append(t)
            cells.append((c, tiles.index(t)))
    assert len(tiles) < 256
    out.append(len(tiles))
    for t in tiles:
        for y in range(8):
            r = t[y * 8:(y + 1) * 8]
            out += [(r[0] << 4) | r[1], (r[2] << 4) | r[3], (r[4] << 4) | r[5], (r[6] << 4) | r[7]]
    out += [len(cells) >> 8, len(cells) & 255]
    for c, t in cells: out += [c >> 8, c & 255, t]
    return bytes(out), len(tiles), len(cells)

def preview(name, cols, px=None):
    os.makedirs(os.path.join(ROOT, 'out', 'items'), exist_ok=True)
    pal = list(PAL0)
    for k, c in cols.items(): pal[k] = c
    im = Image.new('P', (W, H))
    flat = []
    for c in pal: flat += list(c)
    im.putpalette(flat + [0] * (768 - len(flat)))
    im.putdata(px if px is not None else ORIG)
    im = im.convert('RGB').resize((W * 2, H * 2), Image.NEAREST)
    im.save(os.path.join(ROOT, 'out', 'items', name + '.png'))
    return im

# ---------------------------------------------------------------- cloth colours
def cloth(dark, body, mid, lit, nose):
    return {1: md(*dark), 2: md(*body), 3: md(*mid), 4: md(*lit), 7: md(*nose)}

CLOTHS = {
    'blue':    cloth((0,0,2), (0,1,4), (0,2,5), (1,3,6), (2,5,7)),
    'red':     cloth((2,0,0), (4,0,0), (5,1,1), (6,2,2), (7,4,4)),
    'grey':    cloth((1,1,1), (2,2,3), (3,3,4), (4,4,5), (6,6,7)),
    'purple':  cloth((1,0,2), (2,0,3), (3,1,4), (4,2,5), (6,4,7)),
    'gold':    cloth((3,2,0), (4,3,0), (5,4,1), (6,5,2), (7,7,4)),
    'orange':  cloth((3,1,0), (5,2,0), (6,3,0), (7,4,1), (7,6,3)),
    'charcoal':cloth((0,0,0), (1,1,1), (1,1,2), (2,2,3), (4,4,5)),
    'green':   cloth((0,2,1), (0,3,1), (0,4,1), (1,4,2), (2,6,3)),   # the game's own green
    'teal':    cloth((0,1,2), (0,2,3), (0,3,4), (1,4,5), (3,6,7)),
    'royal':   cloth((0,0,3), (1,1,5), (1,2,6), (2,3,7), (4,5,7)),
}

# ---------------------------------------------------------------- pictures for the skins
FONT = {   # 5x7 pixel letters, rows top to bottom ('#' set)
 'A': [".###.","#...#","#...#","#####","#...#","#...#","#...#"], 'D': ["####.","#...#","#...#","#...#","#...#","#...#","####."],
 'E': ["#####","#....","#....","####.","#....","#....","#####"], 'G': [".###.","#...#","#....","#.###","#...#","#...#",".###."],
 'L': ["#....","#....","#....","#....","#....","#....","#####"], 'M': ["#...#","##.##","#.#.#","#.#.#","#...#","#...#","#...#"],
 'N': ["#...#","##..#","#.#.#","#.#.#","#..##","#...#","#...#"], 'O': [".###.","#...#","#...#","#...#","#...#","#...#",".###."],
 'P': ["####.","#...#","#...#","####.","#....","#....","#...."], 'S': [".####","#....","#....",".###.","....#","....#","####."],
 '-': [".....",".....",".....","####.",".....",".....","....."], '8': [".###.","#...#","#...#",".###.","#...#","#...#",".###."],
 't': [".#...",".#...","###..",".#...",".#...",".#..#","..##."], 'h': ["#....","#....","#.##.","##..#","#...#","#...#","#...#"],
 'e': [".....",".....",".###.","#...#","#####","#....",".###."], 's': [".....",".....",".####","#....",".###.","....#","####."],
 'o': [".....",".....",".###.","#...#","#...#","#...#",".###."], 'p': [".....",".....","####.","#...#","####.","#....","#...."],
}

class Pic:
    def __init__(self, w, h): self.w, self.h, self.p = w, h, [None] * (w * h)
    def set(self, x, y, c):
        x, y = int(x), int(y)
        if 0 <= x < self.w and 0 <= y < self.h: self.p[y * self.w + x] = c
    def get(self, x, y): return self.p[y * self.w + x] if 0 <= x < self.w and 0 <= y < self.h else None
    def text(self, s, x, y, c, scale=1, shadow=None):
        for pass_ in (0, 1):
            if pass_ == 0 and shadow is None: continue
            cx = x
            for ch in s:
                g = FONT[ch]
                for r in range(7):
                    for k in range(5):
                        if g[r][k] == '#':
                            for a in range(scale):
                                for b in range(scale):
                                    if pass_ == 0: self.set(cx + k * scale + a + 1, y + r * scale + b + 1, shadow)
                                    else: self.set(cx + k * scale + a, y + r * scale + b, c)
                cx += 6 * scale
    def outline(self, c):            # an outline round everything drawn so far
        add = []
        for y in range(self.h):
            for x in range(self.w):
                if self.get(x, y) is None and any(self.get(x + dx, y + dy) not in (None, c) for dx, dy in ((1,0),(-1,0),(0,1),(0,-1))):
                    add.append((x, y))
        for x, y in add: self.set(x, y, c)
    def poly(self, pts, c):
        for y in range(self.h):
            for x in range(self.w):
                if G.point_in_poly(x + 0.5, y + 0.5, pts): self.set(x, y, c)
    def disc(self, cx, cy, r, c):
        for y in range(self.h):
            for x in range(self.w):
                if (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 <= r * r: self.set(x, y, c)

def text_w(s, scale=1): return len(s) * 6 * scale - scale

def pic_crown():
    p = Pic(64, 32)
    p.poly([(14, 26), (14, 10), (22, 17), (32, 5), (42, 17), (50, 10), (50, 26)], 11)
    for x in range(15, 50): p.set(x, 22, 8); p.set(x, 23, 8)
    for cx, cy in ((14, 9), (32, 4), (50, 9)): p.disc(cx, cy, 2.2, 14)
    for cx in (23, 32, 41): p.disc(cx, 19, 1.6, 12)
    p.outline(12)
    return p

def pic_flame():
    p = Pic(48, 32)
    outer = [(24, 1), (30, 9), (36, 6), (37, 16), (40, 14), (40, 24), (34, 31), (14, 31), (8, 24), (8, 15), (12, 18), (13, 9), (18, 12)]
    inner = [(24, 10), (28, 17), (31, 15), (32, 23), (28, 30), (20, 30), (16, 24), (17, 18), (20, 20)]
    core = [(24, 19), (27, 25), (24, 30), (21, 25)]
    p.poly(outer, 10); p.poly(inner, 11); p.poly(core, 14)
    p.outline(12)
    return p

def pic_bolt():
    p = Pic(48, 32)
    p.poly([(28, 1), (12, 18), (22, 18), (16, 31), (36, 12), (26, 12), (34, 1)], 14)
    p.outline(11); p.outline(12)
    return p

def pic_eight():
    p = Pic(40, 32)
    p.disc(20, 16, 15, 12); p.disc(20, 16, 7, 14)
    p.text('8', 18, 13, 12)
    p.disc(14, 9, 2, 13)
    return p

def pic_neopool():
    p = Pic(96, 32)
    s = 'NEO-POOL'
    p.text(s, (96 - text_w(s, 2)) // 2, 2, 14, scale=2, shadow=12)
    p.text('MD', (96 - text_w('MD')) // 2, 22, 11, shadow=12)
    for x in range(14, 36): p.set(x, 25, 11)
    for x in range(60, 82): p.set(x, 25, 11)
    return p

def pic_segashop():                   # one line: "the" in gold, "SEGAshop" in cream
    s1, s2 = 'the', 'SEGAshop'
    w = text_w(s1 + s2, 2) + 2
    p = Pic(w + (8 - w % 8) % 8, 16)
    x0 = (p.w - w) // 2
    p.text(s1, x0, 1, 11, scale=2, shadow=12)
    p.text(s2, x0 + len(s1) * 12, 1, 14, scale=2, shadow=12)
    return p

def place(pic):
    """the picture in the middle of the cloth (on the tile grid), over the table's own pixels"""
    px = list(ORIG)
    x0 = 160 - pic.w // 2; y0 = 112 - pic.h // 2
    x0 -= x0 % 8; y0 -= y0 % 8
    for y in range(pic.h):
        for x in range(pic.w):
            c = pic.get(x, y)
            if c is not None: px[(y0 + y) * W + x0 + x] = c
    return px

# ---------------------------------------------------------------- carpets (slots 0, 5, 6, 15; also 14 cream, 12 black)
def carpet_px_all(fn):
    px = list(ORIG)
    for i in range(W * H):
        if CARPET[i]:
            x, y = i % W, i // W
            c = fn(x, y)
            if SHADED[i]: c = SHADOW.get(c, c)
            px[i] = c
    return px

def cp_circuit(x, y):
    u, v = x & 15, y & 15
    if (u, v) in ((4, 4), (12, 12)): return 14
    if abs(u - 4) + abs(v - 4) == 1 or abs(u - 12) + abs(v - 12) == 1: return 15
    if v == 4 and u >= 4 or u == 12 and v <= 12 and v >= 4: return 6
    if u == 4 and v >= 4 and ((y >> 4) & 1) or v == 12 and u <= 12 and ((x >> 4) & 1): return 6
    return 5

def cp_checker(x, y):
    return 6 if ((x >> 4) + (y >> 4)) & 1 else 5

def cp_neon(x, y):
    u, v = x & 15, y & 15
    if u == 0 or v == 0: return 15
    if u == 1 or v == 1: return 6
    return 5

def cp_tartan(x, y):
    u, v = x & 31, y & 31
    a = 6 if u < 8 else 5
    b = 6 if v < 8 else 5
    c = 6 if (a == 6 or b == 6) else 5
    if u in (16, 17) or v in (16, 17): c = 15 if ((x + y) & 1) else c
    if u == 24 or v == 24: c = 14 if ((x ^ y) & 1) else c
    return c

def cp_velvet(x, y):
    u, v = x & 15, y & 15
    if abs(u - 8) + abs(v - 8) <= 1: return 15 if (u, v) == (8, 8) else 6
    if (u + v) % 4 == 0 and (u - v) % 8 == 0: return 6
    return 5

CARPETS = {   # backdrop/panels 0, base 5, line 6, accent 15
    'circuit': ({0: md(0,1,0), 5: md(0,2,1), 6: md(1,4,2), 15: md(4,7,3)}, cp_circuit),
    'checker': ({0: md(0,0,0), 5: md(1,1,1), 6: md(5,5,5), 15: md(7,7,7)}, cp_checker),
    'neon':    ({0: md(1,0,2), 5: md(0,0,1), 6: md(3,0,4), 15: md(7,2,7)}, cp_neon),
    'tartan':  ({0: md(1,0,0), 5: md(3,0,0), 6: md(1,2,1), 15: md(6,6,2)}, cp_tartan),
    'velvet':  ({0: md(1,0,1), 5: md(3,0,1), 6: md(5,1,2), 15: md(7,5,3)}, cp_velvet),
}

# ---------------------------------------------------------------- cues (PAL2: 1 dark rim, 2 black, 3-6 greens, 7 yellow,
# 8 orange, 9 orange-red, 10 red, 11 dark blue, 12 blue-grey, 13 cream, 14 light grey, 15 white)
def cue_data(tip=11, ferrule=15, edge=7, shaft=8, butt=10):
    m = {11: tip, 15: ferrule, 7: edge, 8: shaft, 10: butt, 0: 0}
    out = []
    for k in range(GC.PIECES):
        for i in range(GC.ANGLES):
            t = [m[c] for c in GC.piece(k, i * 90.0 / (GC.ANGLES - 1))]
            for y in range(8):
                r = t[y * 8:(y + 1) * 8]
                out += [(r[0] << 4) | r[1], (r[2] << 4) | r[3], (r[4] << 4) | r[5], (r[6] << 4) | r[7]]
    return bytes(out)

# ---------------------------------------------------------------- the rewards (id, name, type, milestone)
# rule: {stat: minimum} on the save's stats as the game sends them (src/items.h, rewards 'P' packet);
# 'mask' rules need every bit
def look(kind, cols, px):
    data, nt, nc = patch(cols, px)
    return data

ITEMS = []
def add(id_, name, type_, goal, rule, data, pv=None):
    assert len(name) <= 16 and 1 <= id_ <= 63
    ITEMS.append(dict(id=id_, name=name, type=type_, goal=goal, rule=rule, data=base64.b64encode(data).decode(), size=len(data)))
    if pv is not None: preview('%02d_%s' % (id_, name.replace(' ', '_').lower()), *pv)

def table_item(id_, name, goal, rule, key):
    cols = CLOTHS[key]; add(id_, name, T_TABLE, goal, rule, look(T_TABLE, cols, None), (cols, None))

def skin_item(id_, name, goal, rule, key, pic, extra=None):
    cols = dict(CLOTHS[key]); px = place(pic)
    if extra: cols.update(extra)
    data = look(T_SKIN, cols, px)
    if id_: add(id_, name, T_SKIN, goal, rule, data, (cols, px))
    return data, cols, px

def carpet_item(id_, name, goal, rule, key):
    cols, fn = CARPETS[key]; px = carpet_px_all(fn)
    add(id_, name, T_CARPET, goal, rule, look(T_CARPET, cols, px), (cols, px))

table_item(1,  "CLASSIC BLUE",     "Finish your first game",        {"played": 1},  'blue')
table_item(2,  "TOURNAMENT RED",   "Play 10 games",                 {"played": 10}, 'red')
table_item(3,  "STEEL GREY",       "Play 25 games",                 {"played": 25}, 'grey')
table_item(4,  "MIDNIGHT PURPLE",  "Play 50 games",                 {"played": 50}, 'purple')
skin_item(5,   "GOLD LEAF",        "Play 100 games",                {"played": 100}, 'gold', pic_crown())
add(6,  "MAPLE CUE",    T_CUE, "Win 5 games",                       {"won": 5},    cue_data(shaft=13, edge=15, butt=8))
add(7,  "EBONY CUE",    T_CUE, "Win 25 games",                      {"won": 25},   cue_data(shaft=1, edge=12, butt=2, ferrule=14))
add(8,  "GOLD CUE",     T_CUE, "Win 100 games",                     {"won": 100},  cue_data(shaft=7, edge=13, butt=8))
skin_item(9,   "HOT STREAK",       "Win 5 games in a row",          {"streak": 5}, 'orange', pic_flame())
add(10, "IVORY CUE",    T_CUE, "Pot 8 balls in one visit",          {"run": 8},    cue_data(shaft=15, edge=14, butt=13, ferrule=12))
skin_item(11,  "LIGHTNING",        "Make a break-and-run",          {"breakrun": 1}, 'charcoal', pic_bolt())
skin_item(12,  "LUCKY 8",          "Win a game on the break",       {"dish": 1},   'green', pic_eight())
add(13, "CHAMPION CUE", T_CUE, "Beat a PRO CPU",                    {"cpumask": 8},  cue_data(shaft=10, edge=9, butt=2, ferrule=15))
carpet_item(14, "CIRCUIT BOARD",   "Beat a CPU at all four levels", {"cpumask": 15}, 'circuit')
carpet_item(15, "CHECKERBOARD",    "Play every game mode (not practice)", {"modes": 0x7FF}, 'checker')
carpet_item(16, "NEON GRID",       "Play 10 link or online games",  {"linkplayed": 10}, 'neon')
skin_item(17,  "NEO-POOL MD",      "Win 10 link or online games",   {"linkwon": 10}, 'teal', pic_neopool())
carpet_item(18, "TARTAN",          "Play 50 safety shots",          {"safeties": 50}, 'tartan')
add(19, "SNIPER CUE",   T_CUE, "Pot a ball the length of the table", {"longpot": 3600}, cue_data(shaft=12, edge=14, butt=1, ferrule=15, tip=3))
carpet_item(20, "VELVET LOUNGE",   "Spend 20 hours at the table",   {"hours": 20}, 'velvet')

# the private one: theSEGAshop (an item file, not in the catalogue)
SEGA_ID = 63
sega_data, sega_cols, sega_px = skin_item(0, "THESEGASHOP", "", {}, 'royal', pic_segashop())
preview('63_thesegashop', sega_cols, sega_px)

if __name__ == '__main__':
    web = os.path.join(ROOT, 'adapter', 'web', 'npl_items.js')
    with open(web, 'w') as f:
        f.write("/* npl_items.js - the rewards (tools/gen_items.py; item data: src/items.h). Made by the tool: don't edit. */\n")
        f.write("var NPL_ITEMS = " + json.dumps(ITEMS, indent=0) + ";\n")
        f.write("if (typeof module !== 'undefined') module.exports = NPL_ITEMS;\n")
    priv = dict(id=SEGA_ID, name="THESEGASHOP", type=T_SKIN, data=base64.b64encode(sega_data).decode())
    with open(os.path.join(ROOT, 'out', 'items', 'thesegashop.npitem'), 'w') as f: json.dump(dict(npitem=1, items=[priv]), f)
    for it in ITEMS: print('%2d %-16s type %d %5d bytes  %s' % (it['id'], it['name'], it['type'], it['size'], it['goal']))
    print('theSEGAshop', len(sega_data), 'bytes; total', sum(i['size'] for i in ITEMS) + len(sega_data))
