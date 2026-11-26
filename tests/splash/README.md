Splash check on the PC
======================
`src/splash.c` built against a stand-in for SGDK (`genesis.h` here) and a tiny VDP model (`fakevdp.c`:
plane A with per-line H-scroll, sprites with the 20-per-line / 320-pixels-per-line limits, the
shadow/highlight operators, CRAM). It runs the whole splash, saves the frames you ask for as PPM and
reports the worst sprite load on a line.

    gcc -O2 -w -Itests/splash -o /tmp/splashsim src/splash.c tests/splash/fakevdp.c
    mkdir -p /tmp/ss && /tmp/splashsim /tmp/ss 100 200 300 400 500     # frames to save
    PAL=1 /tmp/splashsim /tmp/ss                                       # 50 Hz timing

Expect: `frames 645, worst sprites/line 14, worst sprite px/line 280, lines over the limit 0` (PAL: 538 frames).
It is a check of the splash's own logic and limits, not an emulator: the real test is tools/shots.sh.
