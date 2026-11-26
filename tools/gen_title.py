#!/usr/bin/env python3
"""Title-screen art for the Mega Drive port, generated from the ORIGINAL Neo Geo art pipeline.

Sources (all in the repo, nothing reconstructed from screenshots):
  reference/neogeo-src/tools/make_art.py   background_title(): argyle carpet, neon studs, bottom band,
                                           rules panel (run here, unchanged, imported as a module)
  reference/neogeo-src/assets/pool.gif     the Neo Geo C-ROM tile sheet make_art.py builds: ball, shadow
                                           and the 14x3 'NEO-POOL' logo tiles (Poppins Bold, which this
                                           script re-renders and checks against the sheet when installed)
  reference/neogeo-src/art.h               the Neo Geo palettes (logo ramp, ball, shadow, text)
  res/fonts/unscii8.png                    the fix-layer font: ngdevkit's base-srom-text-shadow is unscii8
                                           (public domain) with a +1,+1 drop shadow, rebuilt here the same way

Mega Drive conversion:
  * Neo Geo 4-bit channels -> MD 3-bit: round(v * 7 / 15)
  * background (320x224, 8x8 tiles) -> PAL0/PAL1, 13 colours each + colour 0 (the backdrop) shared,
    neon studs NA/NB in slots 14/15 of both (animated at run time like the original's bg palettes)
  * PAL2: logo ramp 1..11 (cycled at run time), 12 white (also the text), 13/14 logo outline/drop shadow,
    15 text shadow
  * PAL3: the four ball colourings (reduced to fit) + the two shadow greens
  * the logo's 40-frame hardware-shrink intro is pre-rendered (Neo Geo zoom: columns h+1 px wide,
    48*(v+1)/256 lines tall), one tile set per frame, deduplicated

Output: res/title_art.h (C data, included by src/title.c) and res/title_preview.png (reference render
of a finished frame: background + logo + text, for comparison). Deterministic: same input, same bytes.
"""
import importlib.util, os, sys
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NG = os.path.join(ROOT, 'reference', 'neogeo-src')

# ----------------------------------------------------------------------------- the original generator
spec = importlib.util.spec_from_file_location('make_art', os.path.join(NG, 'tools', 'make_art.py'))
ma = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ma)

def parse_art_h():
    import re
    src = open(os.path.join(NG, 'art.h')).read()
    defs = {k: int(v, 0) for k, v in re.findall(r'#define\s+(\w+)\s+(0x[0-9a-fA-F]+|\d+)', src)}
    enum = {k: int(v) for k, v in re.findall(r'(PAL_\w+)\s*=\s*(\d+)', src)}
    body = src[src.index('art_pal[ART_NUM_PALS][16]'):]
    rows = re.findall(r'\{([^{}]*)\}', body)
    pals = [[int(x, 16) for x in r.split(',')] for r in rows[:enum['ART_NUM_PALS'] if 'ART_NUM_PALS' in enum else 42]]
    return defs, enum, pals

DEFS, ENUM, NGPAL = parse_art_h()

sheet = Image.open(os.path.join(NG, 'assets', 'pool.gif'))
SHEET = sheet.load()
def ng_tile(n):
    return [[SHEET[n * 16 + x, y] for x in range(16)] for y in range(16)]

def check_logo_font():
    """Re-render the logo with the original code if its font is here and confirm it matches the sheet."""
    cands = ['/usr/share/fonts/truetype/google-fonts/Poppins-Bold.ttf',
             '/usr/share/fonts/truetype/sand-box/google/Poppins/Poppins-Bold.ttf']
    for c in cands:
        if os.path.exists(c):
            break
    else:
        return 'not checked (Poppins-Bold not installed; using the tiles in pool.gif)'
    old_tt = ma.ImageFont.truetype
    def tt(path, size, *a, **k):
        if 'Poppins' in str(path) or 'DejaVu' in str(path):
            path = c
        return old_tt(path, size, *a, **k)
    ma.ImageFont.truetype = tt
    try:
        tiles = ma.art_logo()
    finally:
        ma.ImageFont.truetype = old_tt
    t0 = DEFS['T_LOGO']
    flat = lambda t: [p for row in t for p in row]
    ok = all(flat(tiles[i]) == flat(ng_tile(t0 + i)) for i in range(len(tiles)))
    return 'matches pool.gif' if ok else 'DIFFERS from pool.gif (sheet used)'

# ----------------------------------------------------------------------------- colour helpers
def md3(c):
    return tuple(int(round(v * 7 / 15)) for v in c)

def w2c4(w):
    return ((w >> 8) & 15, (w >> 4) & 15, w & 15)

def mdword(c3):
    r, g, b = c3
    return (b << 9) | (g << 5) | (r << 1)

def rgb8(c3):
    return tuple(v * 36 for v in c3)          # 0..252, how the MD DAC roughly maps

# ----------------------------------------------------------------------------- 8x8 tile helpers
def tile_bytes(px):
    """64 palette indices (row-major) -> 8 u32 words, 4bpp."""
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
    def add(self, t):
        if t not in self.index:
            self.index[t] = len(self.tiles)
            self.tiles.append(t)
        return self.index[t]

# ----------------------------------------------------------------------------- background
NEON = ('NA', 'NB')
def build_background():
    cv = ma.background_title()
    H, W = len(cv), len(cv[0])
    assert (W, H) == (320, 224), (W, H)
    tiles = []
    from collections import Counter
    freq = Counter()
    for ty in range(28):
        for tx in range(40):
            t = [cv[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)]
            t = [p if p in NEON else md3(p) for p in t]
            tiles.append(t)
            freq.update(p for p in t if p not in NEON)
    order = [c for c, _ in sorted(freq.items(), key=lambda kv: (-kv[1], kv[0]))]
    backdrop = order[0]
    # PAL0: backdrop + the 13 next most common; PAL1: backdrop + whatever the remaining tiles need
    pal0 = order[1:14]
    rest = set()
    for t in tiles:
        cs = set(p for p in t if p not in NEON and p != backdrop)
        if not cs <= set(pal0):
            rest |= cs
    pal1 = sorted(rest, key=lambda c: (-freq[c], c))
    assert len(pal1) <= 13, ('PAL1 overflow', len(pal1))
    pals = []
    for p in (pal0, pal1):
        slots = [backdrop] + list(p) + [(0, 0, 0)] * (13 - len(p))
        pals.append(slots)                      # 14 entries; 14/15 = neon A/B, set at run time
    pool = Pool()
    tmap = []
    for t in tiles:
        cs = set(p for p in t if p not in NEON and p != backdrop)
        pi = 0 if cs <= set(pal0) else 1
        lut = {c: i for i, c in enumerate(pals[pi])}
        lut['NA'], lut['NB'] = 14, 15
        idx = pool.add(tile_bytes([lut[p] for p in t]))
        tmap.append((pi << 13) | idx)
    return pool, tmap, pals, backdrop

# ----------------------------------------------------------------------------- logo
LOGO_COLS, LOGO_ROWS, LOGO_INTRO, LOGO_Y = DEFS['LOGO_COLS'], DEFS['LOGO_ROWS'], 40, 4
LOGO_X0 = 160 - LOGO_COLS * 16 // 2               # 48: left edge of the full-size logo
LOGO_TX, LOGO_TY, LOGO_TW, LOGO_TH = LOGO_X0 // 8, 0, LOGO_COLS * 2, 7   # plane-A box: tiles (6,0) 28x7

# Neo Geo horizontal shrink: which of a sprite column's 16 pixels are drawn for shrink value h (h+1 of them)
ZOOM_X = [
    [0,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0], [0,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0],
    [0,0,0,0,1,0,0,0,1,0,0,0,1,0,0,0], [0,0,1,0,1,0,0,0,1,0,0,0,1,0,0,0],
    [0,0,1,0,1,0,0,0,1,0,0,0,1,0,1,0], [0,0,1,0,1,0,1,0,1,0,0,0,1,0,1,0],
    [0,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0], [1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0],
    [1,0,1,0,1,0,1,0,1,1,1,0,1,0,1,0], [1,0,1,1,1,0,1,0,1,1,1,0,1,0,1,0],
    [1,0,1,1,1,0,1,0,1,1,1,0,1,0,1,1], [1,0,1,1,1,0,1,1,1,1,1,0,1,0,1,1],
    [1,0,1,1,1,0,1,1,1,1,1,0,1,1,1,1], [1,1,1,1,1,0,1,1,1,1,1,0,1,1,1,1],
    [1,1,1,1,1,0,1,1,1,1,1,1,1,1,1,1], [1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1]]
assert all(sum(r) == i + 1 for i, r in enumerate(ZOOM_X))

def logo_pixels():
    """The full 224x48 logo as Neo Geo palette indices (0 = transparent)."""
    t0 = DEFS['T_LOGO']
    img = [[0] * (LOGO_COLS * 16) for _ in range(LOGO_ROWS * 16)]
    for c in range(LOGO_COLS):
        for r in range(LOGO_ROWS):
            t = ng_tile(t0 + c * LOGO_ROWS + r)
            for y in range(16):
                for x in range(16):
                    img[r * 16 + y][c * 16 + x] = t[y][x]
    return img

def logo_frame(img, logo_t):
    """Plane-A box (224x56) for intro step logo_t (1..40), placed exactly as the original's draw_title."""
    h = 15 if logo_t >= LOGO_INTRO else (logo_t * 3) >> 3
    v = 255 if logo_t >= LOGO_INTRO else (logo_t * 51) >> 3
    cw, hh = h + 1, (LOGO_ROWS * 16 * (v + 1)) >> 8
    left0 = 160 - (LOGO_COLS * cw) // 2
    top = LOGO_Y + (LOGO_ROWS * 16 - hh) // 2
    box = [[0] * (LOGO_TW * 8) for _ in range(LOGO_TH * 8)]
    keep = [i for i in range(16) if ZOOM_X[h][i]]
    for c in range(LOGO_COLS):
        for i, sx in enumerate(keep):
            X = left0 + c * cw + i - LOGO_X0
            for j in range(hh):
                sy = ((2 * j + 1) * LOGO_ROWS * 16) // (2 * hh)      # vertical shrink: evenly dropped lines
                Y = top + j - LOGO_TY * 8
                if 0 <= X < LOGO_TW * 8 and 0 <= Y < LOGO_TH * 8:
                    box[Y][X] = img[sy][c * 16 + sx]
    return box

def build_logo():
    img = logo_pixels()
    pool = Pool()
    pool.add(tuple([0] * 8))                   # tile 0 = empty
    frames = []
    for t in range(1, LOGO_INTRO + 1):
        box = logo_frame(img, t)
        cells = []
        for ty in range(LOGO_TH):
            for tx in range(LOGO_TW):
                px = [box[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)]
                cells.append(pool.add(tile_bytes(px)))
        frames.append(cells)
    return pool, frames, img

# ----------------------------------------------------------------------------- font (fix layer)
FONT_FIRST, FONT_LAST = 32, 127
def build_font():
    src = Image.open(os.path.join(ROOT, 'res', 'fonts', 'unscii8.png')).convert('RGB')
    S = src.load()
    glyphs = []
    for ch in range(FONT_FIRST, FONT_LAST + 1):
        k = ch - 32
        ox, oy = 2 + (k % 32) * 8, 1 + (k // 32) * 8      # ngdevkit: -crop 256x24+2+1, 8x8 cells
        on = [[min(S[ox + x, oy + y]) >= 179 for x in range(8)] for y in range(8)]   # -fuzz 30% white
        px = [0] * 64
        for y in range(8):                                  # +1,+1 shadow first, glyph on top
            for x in range(8):
                if on[y][x] and x < 7 and y < 7:
                    px[(y + 1) * 8 + x + 1] = 15
        for y in range(8):
            for x in range(8):
                if on[y][x]:
                    px[y * 8 + x] = 12
        glyphs.append(tile_bytes(px))
    return glyphs

# ----------------------------------------------------------------------------- balls and shadow
def build_balls():
    """PAL3: 4 ball colourings + shadow, 15 colours. Returns (palette, tilesets) where each tileset is
    the 16x16 sprite as 4 MD tiles in sprite (column-major) order."""
    ball = ng_tile(DEFS['T_BALL'])
    shadow = ng_tile(DEFS['T_SHADOW'])
    from collections import Counter
    use = Counter(p for row in ball for p in row if p)
    kinds = [ENUM['PAL_CUE'], ENUM['PAL_RED'], ENUM['PAL_YELLOW'], ENUM['PAL_BLACK']]
    sh = [md3(w2c4(w)) for w in NGPAL[ENUM['PAL_SHADOW']][1:3]]
    # per ball: MD colour of each index; merge the least used until everything fits 13 slots
    maps = []
    for k in kinds:
        maps.append({i: md3(w2c4(NGPAL[k][i])) for i in use})
    def distinct():
        return sorted(set(c for m in maps for c in m.values()))
    def dist(a, b):
        return sum((x - y) ** 2 for x, y in zip(a, b))
    while len(distinct()) > 13:
        best = None                                # cheapest merge of two colours within one ball
        for bi, m in enumerate(maps):
            cols = sorted(set(m.values()))
            for a in cols:
                for b in cols:
                    if a >= b:
                        continue
                    wa = sum(use[i] for i in m if m[i] == a)
                    wb = sum(use[i] for i in m if m[i] == b)
                    cost = dist(a, b) * min(wa, wb)
                    if best is None or cost < best[0]:
                        best = (cost, bi, a, b, wa, wb)
        _, bi, a, b, wa, wb = best
        keep, drop = (a, b) if wa >= wb else (b, a)
        for i in maps[bi]:
            if maps[bi][i] == drop:
                maps[bi][i] = keep
    pal = distinct()
    pal = [(0, 0, 0)] + pal + [(0, 0, 0)] * (13 - len(pal)) + sh
    lut = {c: i for i, c in enumerate(pal[:14]) if i}
    def sprite(img, f):
        out = []
        for tx in range(2):
            for ty in range(2):
                out.append(tile_bytes([f(img[ty * 8 + y][tx * 8 + x]) for y in range(8) for x in range(8)]))
        return out
    sets = [sprite(ball, lambda p, m=m: lut[m[p]] if p else 0) for m in maps]
    sets.append(sprite(shadow, lambda p: 13 + p if p else 0))
    return pal, sets

# ----------------------------------------------------------------------------- output
def c_tiles(name, tiles):
    s = ['static const u32 %s[%d] = {' % (name, len(tiles) * 8)]
    for t in tiles:
        s.append('    ' + ','.join('0x%08X' % v for v in t) + ',')
    s.append('};')
    return '\n'.join(s)

def c_u16(name, vals, per=16, ty='u16'):
    s = ['static const %s %s[%d] = {' % (ty, name, len(vals))]
    for i in range(0, len(vals), per):
        s.append('    ' + ','.join('0x%04X' % v for v in vals[i:i + per]) + ',')
    s.append('};')
    return '\n'.join(s)

def main():
    bg_pool, bg_map, bg_pals, backdrop = build_background()
    logo_pool, logo_frames, logo_img = build_logo()
    font = build_font()
    ball_pal, ball_sets = build_balls()
    logo_check = check_logo_font()

    logo_ng = [w2c4(w) for w in NGPAL[ENUM['PAL_LOGO']]]
    text_ng = NGPAL[ENUM['PAL_TEXT']]
    pal2 = [md3(c) for c in logo_ng[:15]] + [md3(w2c4(text_ng[2]))]
    assert md3(w2c4(text_ng[1])) == pal2[12], 'text fill must equal logo white'

    # per-frame tile lists (unique, in first-use order) and maps into them
    frame_tiles, frame_maps = [], []
    for cells in logo_frames:
        order = []
        for c in cells:
            if c and c not in order:
                order.append(c)
        frame_tiles.append(order)
        frame_maps.append([0 if c == 0 else 1 + order.index(c) for c in cells])
    logo_slot = 1 + max(len(o) for o in frame_tiles)

    L = ['/* title_art.h - GENERATED by tools/gen_title.py from the original Neo Geo art pipeline.',
         ' * Do not edit by hand. Logo re-render check: %s */' % logo_check,
         '#ifndef TITLE_ART_H', '#define TITLE_ART_H', '',
         '#define TA_BG_TILES      %d' % len(bg_pool.tiles),
         '#define TA_LOGO_TILES    %d     /* unique tiles over all intro frames (0 = empty) */' % len(logo_pool.tiles),
         '#define TA_LOGO_SLOT     %d     /* VRAM tiles per logo buffer (most any frame needs, +1 empty) */' % logo_slot,
         '#define TA_LOGO_FRAMES   %d' % len(logo_frames),
         '#define TA_LOGO_TX       %d' % LOGO_TX, '#define TA_LOGO_TY       %d' % LOGO_TY,
         '#define TA_LOGO_TW       %d' % LOGO_TW, '#define TA_LOGO_TH       %d' % LOGO_TH,
         '#define TA_FONT_FIRST    %d' % FONT_FIRST, '#define TA_FONT_TILES    %d' % len(font),
         '#define TA_NEON_A        14', '#define TA_NEON_B        15', '']
    L.append(c_tiles('ta_bg_tiles', bg_pool.tiles))
    L.append(c_u16('ta_bg_map', bg_map, 40))
    pw = []
    neon0 = [mdword(md3(w2c4(DEFS['NEON_A_START']))), mdword(md3(w2c4(DEFS['NEON_B_START'])))]
    for p in bg_pals:
        pw += [mdword(c) for c in p] + neon0          # neons start where art.h's NEON_*_START say
    L.append(c_u16('ta_bg_pal', pw))
    L.append(c_u16('ta_pal2', [mdword(c) for c in pal2]))
    L.append(c_u16('ta_pal3', [mdword(c) for c in ball_pal]))
    L.append('/* the original logo ramp (Neo Geo PAL_LOGO 1..11) as MD colours, rotated at run time */')
    L.append(c_u16('ta_logo_ramp', [mdword(md3(c)) for c in logo_ng[1:12]]))
    L.append('/* Neo Geo 4-bit channel -> MD 3-bit, for the neon colours computed at run time */')
    L.append('static const u8 ta_c4to3[16] = {%s};' % ','.join(str(int(round(v * 7 / 15))) for v in range(16)))
    L.append(c_tiles('ta_logo_tiles', logo_pool.tiles))
    L.append(c_u16('ta_logo_ftiles', [t for o in frame_tiles for t in o]))
    offs, n = [], 0
    for o in frame_tiles:
        offs.append(n); n += len(o)
    offs.append(n)
    L.append(c_u16('ta_logo_foff', offs))
    L.append('static const u8 ta_logo_fmap[%d][%d] = {' % (len(frame_maps), LOGO_TW * LOGO_TH))
    for m in frame_maps:
        L.append('    {' + ','.join(str(v) for v in m) + '},')
    L.append('};')
    L.append(c_tiles('ta_font', font))
    L.append('/* 16x16 ball sprites (cue, red, yellow, black) then the shadow, 4 tiles each, sprite order */')
    L.append(c_tiles('ta_ball_tiles', [t for s in ball_sets for t in s]))
    L += ['', '#endif', '']
    out = os.path.join(ROOT, 'res', 'title_art.h')
    with open(out, 'w') as f:
        f.write('\n'.join(L))

    # reference render: background + finished logo + static text, as MD colours
    W, H = 320, 224
    im = Image.new('RGB', (W, H))
    P = im.load()
    def tpix(t, x, y):
        return (t[y] >> (28 - 4 * x)) & 15
    neon = [md3(w2c4(DEFS['NEON_A_START'])), md3(w2c4(DEFS['NEON_B_START']))]
    for ty in range(28):
        for tx in range(40):
            e = bg_map[ty * 40 + tx]
            t, pal = bg_pool.tiles[e & 0x7FF], bg_pals[e >> 13] + neon
            for y in range(8):
                for x in range(8):
                    P[tx * 8 + x, ty * 8 + y] = rgb8(pal[tpix(t, x, y)])
    for ty in range(LOGO_TH):
        for tx in range(LOGO_TW):
            t = logo_pool.tiles[logo_frames[-1][ty * LOGO_TW + tx]]
            for y in range(8):
                for x in range(8):
                    c = tpix(t, x, y)
                    if c:
                        P[(LOGO_TX + tx) * 8 + x, (LOGO_TY + ty) * 8 + y] = rgb8(pal2[c])
    im.save(os.path.join(ROOT, 'res', 'title_preview.png'))
    print('bg tiles %d, logo tiles %d (max %d per frame), font %d, PAL1 colours %d, logo check: %s' %
          (len(bg_pool.tiles), len(logo_pool.tiles), logo_slot - 1, len(font),
           sum(1 for c in bg_pals[1][1:] if c != (0, 0, 0)), logo_check))
    print('ball palette', ball_pal)

if __name__ == '__main__':
    main()
