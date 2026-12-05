#!/usr/bin/env python3
"""Neo-Pool MD: the trance genre (v1.1.0), seven songs written from scratch, one script each:
    trance_14  BREAK OF DAWN    break_of_dawn.py
    trance_15  RUN THE RACK     run_the_rack.py
    trance_16  PEARLY GATES     pearly_gates.py
    trance_17  SNAKE CHARMER    snake_charmer.py
    trance_18  DEEP SPACE DUB   deep_space_dub.py
    trance_19  HIGH SCORE       high_score.py
    trance_20  LAST ORDERS      last_orders.py
Each runs in its own process (some add their own register writes to the VGM writer).
    python3 tools/trance/gen_trance.py      -> res/music/chip/trance_14.vgm .. trance_20.vgm  (deterministic)
"""
import os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
SONGS = ['break_of_dawn', 'run_the_rack', 'pearly_gates', 'snake_charmer', 'deep_space_dub', 'high_score', 'last_orders']
for s in SONGS:
    subprocess.run([sys.executable, os.path.join(HERE, s + '.py')], check=True)
