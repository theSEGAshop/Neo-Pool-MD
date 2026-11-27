#!/usr/bin/env python3
"""gen_cue.py - res/cue.png: the cue stick drawn in fine aim (main.c's draw_cue), in the HUD's palette (PAL2).

The Mega Drive can't rotate sprites, so the cue is a chain of 8x8 pieces laid along the aim line. Each
piece is a short stretch of cue crossing the tile through its centre at one of 9 angles from 0 to 90
degrees (11.25 apart; main.c flips them for the other three quarters). Along the major axis a piece
spans the whole 8 pixels, so pieces placed 8 pixels apart on that axis join up into one stick.

  tile = piece * 9 + angle      piece 0 tip (blue tip, white ferrule, then shaft), 1 shaft, 2 butt
  the angle is measured from +x towards +y (down the screen); the tip end of the tip piece is the end
  towards -x/-y (the cue ball's side, before any flip).

Colours as the HUD's cue-lift picture: tip 11, ferrule 15, shaft 8 with a 7 top edge, butt 10.
"""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_gfx import P2, save

ANGLES = 9
PIECES = 3
SS = 4                                   # supersampling per pixel side

def piece(kind, a_deg):
    a = math.radians(a_deg)
    ux, uy = math.cos(a), math.sin(a)
    major = max(abs(ux), abs(uy))
    half = 4.0 / major + 0.6             # the stretch of cue inside the tile, end to end
    tile = [0] * 64
    for py in range(8):
        for px in range(8):
            votes = {}
            for sy in range(SS):
                for sx in range(SS):
                    x = px + (sx + 0.5) / SS - 4.0
                    y = py + (sy + 0.5) / SS - 4.0
                    along = x * ux + y * uy          # + towards the butt
                    perp = -x * uy + y * ux          # + below the line (screen y down)
                    width = 1.25 if kind < 2 else 1.6
                    if abs(along) > half or abs(perp) > width: continue
                    if kind == 0 and along < -half + 1.6: c = 11          # the tip
                    elif kind == 0 and along < -half + 3.2: c = 15        # the ferrule
                    elif kind == 2: c = 10                                 # the butt
                    else: c = 7 if perp < -0.35 else 8                     # shaft, lit along its top
                    votes[c] = votes.get(c, 0) + 1
            if votes:
                c, n = max(votes.items(), key=lambda kv: kv[1])
                if sum(votes.values()) >= SS * SS * 0.5: tile[py * 8 + px] = c
    return tile

def main():
    tiles = [piece(k, i * 90.0 / (ANGLES - 1)) for k in range(PIECES) for i in range(ANGLES)]
    w = 8 * len(tiles)
    px = [0] * (w * 8)
    for t, tl in enumerate(tiles):
        for y in range(8):
            for x in range(8):
                px[y * w + t * 8 + x] = tl[y * 8 + x]
    save(px, w, 8, P2, 'cue.png')

if __name__ == '__main__':
    main()
