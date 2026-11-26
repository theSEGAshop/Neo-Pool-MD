#!/usr/bin/env python3
"""Neo-Pool chiptune library: original songs written straight to VGM for SGDK's XGM2 driver, using only
the YM2612 (FM 1-5) and the SN76489 (3 square tones + noise) - no PCM samples, so they stay small.

Channel plan (every song):
  FM 1  kick drum (a sine whose pitch drops over 7 frames)      PSG 1  arpeggios
  FM 2  snare / clap (FM crack + body; a noise snap on top)     PSG 2  chord voice
  FM 3  bass                                                    PSG 3  chord voice, or the lead's echo / harmony
  FM 4  chord / pad                                             noise  hats (and the snares' snap)
  FM 5  lead
The drums are FM because on a real Mega Drive the PSG noise channel sits far below the FM voices.
Times are 16th-note steps; each song's step pattern gives the 60 Hz frames per step.

Run:  python3 tools/gen_chiptunes.py [genre ...]     -> res/music/chip/<genre>_<n>.vgm  (deterministic)
"""
import math, os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import gen_music as GM                       # PATCH, CARRIERS, hz, YM_CLK, YM_FS, PSG_CLK, SPF

OUT = os.path.join(ROOT, 'res', 'music', 'chip')

NOTE = {'C': 0, 'C#': 1, 'Db': 1, 'D': 2, 'D#': 3, 'Eb': 3, 'E': 4, 'F': 5, 'F#': 6, 'Gb': 6, 'G': 7,
        'G#': 8, 'Ab': 8, 'A': 9, 'A#': 10, 'Bb': 10, 'B': 11}
def n(name):
    return 12 * (int(name[-1]) + 1) + NOTE[name[:-1]]
def ns(*names):
    return [n(x) for x in names]

# ----------------------------------------------------------------------------- extra FM patches
# (DT, MUL, TL, RS, AR, AM, D1R, D2R, D1L, RR), listed S1, S2, S3, S4 - as gen_music.PATCH
GM.PATCH.update({
    # kick: one sine carrier (alg 7, the others silent) plus a short bright click; pitch drop is written per frame
    'kick':  dict(alg=7, fb=0, ams=0, fms=0, ops=[(0, 6, 34, 1, 31, 0, 26, 0, 15, 15), (0, 1, 127, 0, 31, 0, 0, 0, 0, 15),
                                                  (0, 1, 127, 0, 31, 0, 0, 0, 0, 15), (0, 1, 0, 0, 31, 0, 11, 8, 15, 15)]),
    # M1-style house organ: three harmonics with a percussive drop to a held level
    'organ': dict(alg=7, fb=2, ams=0, fms=0, ops=[(0, 1, 22, 1, 31, 0, 9, 2, 4, 9), (0, 2, 26, 1, 31, 0, 10, 2, 5, 9),
                                                  (0, 4, 34, 1, 31, 0, 14, 3, 7, 9), (3, 1, 20, 1, 31, 0, 8, 2, 4, 9)]),
    # house piano: bright tine on a mellow body, quick decay
    'piano': dict(alg=4, fb=3, ams=0, fms=0, ops=[(0, 14, 44, 2, 31, 0, 18, 7, 13, 9), (0, 1, 4, 1, 31, 0, 8, 4, 6, 8),
                                                  (3, 1, 30, 1, 31, 0, 11, 5, 7, 8), (7, 2, 12, 1, 31, 0, 9, 4, 6, 8)]),
    # acid bass: one heavily fed-back modulator into one carrier; the modulator level is set per note
    'acid':  dict(alg=4, fb=6, ams=0, fms=0, ops=[(0, 1, 30, 1, 31, 0, 12, 6, 8, 10), (0, 1, 2, 1, 31, 0, 7, 4, 4, 10),
                                                  (0, 1, 127, 0, 31, 0, 0, 0, 0, 15), (0, 1, 127, 0, 31, 0, 0, 0, 0, 15)]),
    # soft square-ish lead with vibrato
    'sqlead': dict(alg=4, fb=5, ams=0, fms=2, ops=[(0, 1, 26, 1, 28, 0, 4, 2, 2, 7), (0, 1, 6, 1, 26, 0, 3, 1, 2, 7),
                                                   (0, 3, 44, 1, 28, 0, 5, 2, 3, 7), (0, 1, 22, 1, 26, 0, 3, 1, 2, 7)]),
    # mellow bell/vibe for deep house melodies
    'vibe':  dict(alg=4, fb=0, ams=0, fms=0, ops=[(0, 7, 34, 1, 31, 0, 9, 4, 15, 8), (0, 2, 8, 1, 31, 0, 6, 3, 15, 6),
                                                  (0, 13, 46, 1, 31, 0, 11, 5, 15, 8), (0, 1, 14, 1, 31, 0, 7, 3, 15, 6)]),
    # warm deep-house chord pad: slow attack, held
    'dpad':  dict(alg=5, fb=2, ams=0, fms=2, ops=[(0, 1, 38, 0, 18, 0, 3, 1, 2, 6), (3, 1, 18, 0, 16, 0, 2, 1, 2, 6),
                                                  (7, 2, 24, 0, 15, 0, 2, 1, 2, 6), (0, 1, 20, 0, 17, 0, 2, 1, 2, 6)]),
    # disco strings: two detuned saw-ish pairs, slow attack; their modulators carry the filter sweeps
    'strings': dict(alg=4, fb=6, ams=0, fms=2, ops=[(0, 1, 30, 1, 20, 0, 3, 1, 2, 7), (3, 1, 6, 1, 18, 0, 2, 1, 2, 7),
                                                    (7, 1, 32, 1, 20, 0, 3, 1, 2, 7), (7, 1, 10, 1, 18, 0, 2, 1, 2, 7)]),
    # slap bass: bright snap that dies fast onto a round body
    'slap':  dict(alg=4, fb=5, ams=0, fms=0, ops=[(0, 3, 24, 2, 31, 0, 18, 8, 10, 10), (0, 1, 4, 1, 31, 0, 9, 4, 5, 10),
                                                  (0, 1, 30, 1, 31, 0, 12, 6, 8, 10), (0, 2, 16, 1, 31, 0, 10, 5, 6, 10)]),
    # big-room lead: one fed-back modulator into three detuned carriers (a supersaw-ish stack)
    'saw':   dict(alg=5, fb=6, ams=0, fms=1, ops=[(0, 1, 22, 1, 31, 0, 4, 2, 2, 7), (3, 1, 10, 1, 30, 0, 3, 1, 2, 7),
                                                  (7, 1, 12, 1, 30, 0, 3, 1, 2, 7), (0, 2, 18, 1, 30, 0, 3, 1, 2, 7)]),
    # pumping chord synth: quick attack, short swell
    'pumpsyn': dict(alg=4, fb=4, ams=0, fms=0, ops=[(0, 1, 28, 1, 28, 0, 8, 4, 4, 8), (3, 1, 6, 1, 26, 0, 7, 3, 3, 8),
                                                    (7, 2, 34, 1, 28, 0, 8, 4, 4, 8), (0, 1, 10, 1, 26, 0, 7, 3, 3, 8)]),
})
OPOFF = (0, 8, 4, 12)

# ----------------------------------------------------------------------------- the writer
class Track:
    def __init__(self, title, step_pattern, bars, loop_bar):
        self.title, self.sp, self.bars, self.loop_bar = title, step_pattern, bars, loop_bar
        self.frames = self.frame(bars * 16)
        self.fm = [[] for _ in range(5)]                       # per channel: note dicts
        self.patch_at = [dict() for _ in range(5)]             # step -> patch name (channel's instrument changes)
        self.pan = ['C'] * 5                                   # stereo: L, R or C per FM channel
        F = self.frames + 64
        self.att = [[15] * F for _ in range(4)]
        self.per = [[None] * F for _ in range(3)]
        self.nctl = [None] * F

    def frame(self, step):
        L = len(self.sp)
        return (step // L) * sum(self.sp) + sum(self.sp[:step % L])

    # --- FM
    def instrument(self, ch, step, name):
        self.patch_at[ch][step] = name

    def note(self, ch, step, length, note, vel=1.0, bend=None, mods=None, fo=0):
        """length in steps; bend: frequency multipliers per frame; mods: {op index: TL} for modulators;
        fo: frames after the step (for 32nd-note stutters)"""
        self.fm[ch].append(dict(step=step, len=length, note=note, vel=vel, bend=bend, mods=mods, fo=fo))

    # --- PSG (per-frame grids; louder sounds win the noise channel)
    def tone(self, ch, step, note, vols, frame_off=0):
        f0 = self.frame(step) + frame_off
        p = max(1, min(1023, int(round(GM.PSG_CLK / (32 * GM.hz(note))))))
        for i, v in enumerate(vols):
            v = max(0, min(15, v))
            if f0 + i < len(self.att[ch]):
                self.att[ch][f0 + i] = v; self.per[ch][f0 + i] = p
        if f0 + len(vols) < len(self.att[ch]) and self.per[ch][f0 + len(vols)] is None:
            self.att[ch][f0 + len(vols)] = 15

    def held(self, ch, step, length, note, vol, decay_every=0, release=3):
        """a PSG note held for `length` steps; its volume (0 loud..15 off) optionally sinks 1 every decay_every frames"""
        f = self.frame(step + length) - self.frame(step)
        vols = [min(15, vol + (i // decay_every if decay_every else 0)) for i in range(max(1, f - 1))]
        vols += [min(15, vols[-1] + k + 1) for k in range(release)]
        self.tone(ch, step, note, vols)

    def noise(self, step, vols, rate=0, white=True, frame_off=0):
        f0 = self.frame(step) + frame_off
        for i, v in enumerate(vols):
            f = f0 + i
            v = max(0, min(15, v))
            if f < len(self.att[3]) and v <= self.att[3][f]:
                self.att[3][f] = v; self.nctl[f] = (rate, white)

    # --- drums
    def kick(self, step, vel=1.0):
        self.note(0, step, 2, n('G1'), vel, bend=[3.2, 2.1, 1.5, 1.2, 1.06, 1.0])
    def hat(self, step, open_=False, vol=0):
        self.noise(step, [v + vol for v in ([7, 8, 9, 10, 11, 12, 13, 14] if open_ else [9, 11, 13])], rate=0)
    def clap(self, step, vol=0):
        self.noise(step, [v + vol for v in [3, 8, 4, 9, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14]], rate=1)
    def snare(self, step, vol=0):
        self.noise(step, [v + vol for v in [2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14]], rate=1)
    def rim(self, step, vol=0):
        self.noise(step, [v + vol for v in [4, 7, 11, 14]], rate=0)
    def shaker(self, step, vol=0):
        self.noise(step, [v + vol for v in [12, 11, 12, 13, 14]], rate=0)
    def crash(self, step):
        self.noise(step, [min(15, 3 + i // 4) for i in range(48)], rate=0)

    # --- output
    def _pan(self, song, f, ch, name):
        p = GM.PATCH[name]
        lr = {'L': 0x80, 'R': 0x40, 'C': 0xC0}[self.pan[ch]]
        song.ym(f, ch, 0xB4, lr | (p['ams'] << 4) | p['fms'], 1)

    def write(self, path):
        from gen_music import Song
        song = Song([1], 1)                                    # used for its register helpers; frames are absolute
        song.frame = lambda step: step
        loop_f = self.frame(self.loop_bar * 16)
        for ch in range(5):
            ns_ = sorted(self.fm[ch], key=lambda x: self.frame(x['step']) + x['fo'])
            patches = sorted(self.patch_at[ch].items())
            cur = None
            def patch_for(step):
                name = None
                for s, nm in patches:
                    if s <= step: name = nm
                return name
            for i, nt in enumerate(ns_):
                f0 = self.frame(nt['step']) + nt['fo']
                f1 = self.frame(nt['step'] + nt['len']) + nt['fo']
                if i + 1 < len(ns_): f1 = min(f1, self.frame(ns_[i + 1]['step']) + ns_[i + 1]['fo'])
                f1 = max(f1, f0 + 1)
                name = patch_for(nt['step'])
                if name != cur:
                    song.patch(f0, ch, name); cur = name
                    self._pan(song, f0, ch, name)
                song.fm_patch[ch] = (name, 0)
                song.fm_note(ch, f0, f1 - f0, nt['note'], nt['vel'])
                if nt['mods']:
                    for op, tl in nt['mods'].items():
                        song.ym(f0, ch, 0x40 + OPOFF[op], tl, 2)
                if nt['bend']:
                    for k, b in enumerate(nt['bend'][1:], 1):
                        if f0 + k >= f1: break
                        fq = GM.hz(nt['note']) * b
                        blk = 0
                        while blk < 7 and fq * 2 ** (21 - blk) / GM.YM_FS >= 2048: blk += 1
                        fn = int(round(fq * 2 ** (21 - blk) / GM.YM_FS))
                        song.ym(f0 + k, ch, 0xA4, (blk << 3) | (fn >> 8), 3)
                        song.ym(f0 + k, ch, 0xA0, fn & 255, 3)
            # at the loop point every channel gets its instrument again (a later change would else carry over)
            name = patch_for(self.loop_bar * 16)
            if name: song.patch(loop_f, ch, name); self._pan(song, loop_f, ch, name)
            before = [nt for nt in ns_ if self.frame(nt['step']) + nt['fo'] < loop_f]
            if name and loop_f and before:                   # a note still ringing keeps its own level
                p = GM.PATCH[name]; att = int(round((1 - before[-1]['vel']) * 20))
                for i in GM.CARRIERS[p['alg']]:
                    song.ym(loop_f, ch, 0x40 + (0, 8, 4, 12)[i], min(127, p['ops'][i][2] + att), 2)
            if loop_f:                                       # and every channel starts with its instrument, as before
                name = patch_for(0)
                if name: song.patch(0, ch, name); self._pan(song, 0, ch, name)
        last_att = [15] * 4; last_per = [None] * 3; last_ctl = None
        for f in range(self.frames):
            force = f == loop_f                                 # the loop restarts with every PSG register known
            for c in range(3):
                p = self.per[c][f]
                if p is not None and (p != last_per[c] or force):
                    song.at(f, [0x50, 0x80 | (c << 5) | (p & 15)], 3); song.at(f, [0x50, (p >> 4) & 63], 3)
                    last_per[c] = p
            ctl = self.nctl[f]
            if ctl is not None and (ctl != last_ctl or force):
                song.at(f, [0x50, 0xE0 | (4 if ctl[1] else 0) | ctl[0]], 3); last_ctl = ctl
            for c in range(4):
                a = self.att[c][f]
                if a != last_att[c] or force:
                    song.at(f, [0x50, 0x90 | (c << 5) | a], 4); last_att[c] = a
        init = bytearray([0x52, 0x22, 0x0B, 0x52, 0x27, 0x00])
        for c in range(4): init += bytes([0x50, 0x90 | (c << 5) | 15])
        body = bytearray(); loop_pos = None
        for f in range(self.frames):
            if f == loop_f: loop_pos = len(init) + len(body)
            for _, d in sorted(song.ev.get(f, []), key=lambda e: e[0]): body += d
            body += b'\x62'
        body += b'\x66'
        data = init + body
        h = bytearray(0x100)
        h[0:4] = b'Vgm '
        struct.pack_into('<I', h, 0x04, 0x100 + len(data) - 4)
        struct.pack_into('<I', h, 0x08, 0x161)
        struct.pack_into('<I', h, 0x0C, GM.PSG_CLK)
        struct.pack_into('<I', h, 0x18, self.frames * GM.SPF)
        struct.pack_into('<I', h, 0x1C, 0x100 + loop_pos - 0x1C)
        struct.pack_into('<I', h, 0x20, (self.frames - loop_f) * GM.SPF)
        struct.pack_into('<I', h, 0x24, 60)
        struct.pack_into('<H', h, 0x28, 0x0009); h[0x2A] = 16
        struct.pack_into('<I', h, 0x2C, GM.YM_CLK)
        struct.pack_into('<I', h, 0x34, 0x100 - 0x34)
        with open(path, 'wb') as fo: fo.write(h + data)
        return len(h) + len(data)

# ----------------------------------------------------------------------------- tempo grids
# A play-timer turn ends on a minute mark, so a minute must be a whole number of phrases:
#   128 BPM: 32 bars a minute (4 x 8-bar phrases); a 16th is 7.03 frames (31 x 7 + 8 per 32 steps)
#   112 BPM: 28 bars a minute (7 x 4-bar phrases); a 16th is 8.04 frames (108 x 8 + 4 x 9 per 112 steps)
SP_128 = [7] * 31 + [8]
SP_112 = [9 if i % 28 == 27 else 8 for i in range(112)]
SP_128_SWING = [8, 6] * 15 + [8, 7]
SP_144 = [6, 6, 6, 7]                         # 144 BPM: 25 frames a beat, 36 bars a minute (minute marks on 4-bar phrases)          # 128 BPM with a garage shuffle: still 225 frames per 2 bars

# ----------------------------------------------------------------------------- instruments (v2)
# The drums are FM: on a real Mega Drive the PSG noise channel is far quieter than the FM voices, so a
# noise-only kit disappears under the music. FM 1 is the kick, FM 2 the snare/clap (with a short noise
# layer for the snap), the noise channel only does hats. (DT, MUL, TL, RS, AR, AM, D1R, D2R, D1L, RR)
GM.PATCH.update({
    'kick2':  dict(alg=7, fb=0, ams=0, fms=0, ops=[(0, 8, 28, 1, 31, 0, 28, 0, 15, 15), (0, 1, 127, 0, 31, 0, 0, 0, 0, 15),
                                                   (0, 1, 127, 0, 31, 0, 0, 0, 0, 15), (0, 1, 0, 0, 31, 0, 9, 6, 15, 15)]),
    # tight snare: a fed-back, high-ratio modulator gives the noisy crack, a short sine body under it,
    # both cut off fast so it ends clean
    'snare2': dict(alg=4, fb=7, ams=0, fms=0, ops=[(0, 15, 6, 2, 31, 0, 18, 12, 15, 15), (0, 1, 4, 2, 31, 0, 16, 12, 15, 15),
                                                   (0, 1, 127, 0, 31, 0, 0, 0, 0, 15), (0, 1, 8, 2, 31, 0, 17, 12, 15, 15)]),
    # reese bass: two FM pairs detuned against each other, so the bass slowly beats and growls
    'reese':  dict(alg=4, fb=4, ams=0, fms=0, ops=[(3, 1, 24, 1, 31, 0, 4, 2, 2, 8), (0, 1, 4, 1, 31, 0, 3, 1, 2, 8),
                                                   (7, 1, 26, 1, 31, 0, 4, 2, 2, 8), (7, 1, 6, 1, 31, 0, 3, 1, 2, 8)]),
    # glass bell: bright strike, long ring
    'gbell':  dict(alg=4, fb=0, ams=0, fms=0, ops=[(0, 7, 28, 1, 31, 0, 8, 3, 15, 7), (0, 2, 6, 1, 31, 0, 5, 2, 15, 6),
                                                   (3, 13, 40, 1, 31, 0, 10, 4, 15, 7), (0, 1, 12, 1, 31, 0, 6, 2, 15, 6)]),
    # choir "aah": one soft modulator into three carriers on the 1st, 2nd and 3rd harmonics, slow, with vibrato
    'choir':  dict(alg=5, fb=2, ams=0, fms=3, ops=[(0, 1, 36, 0, 14, 0, 2, 1, 2, 6), (0, 1, 18, 0, 13, 0, 2, 1, 2, 6),
                                                   (3, 2, 26, 0, 12, 0, 2, 1, 2, 6), (7, 3, 32, 0, 12, 0, 2, 1, 2, 6)]),
    # warm square lead
    'wlead':  dict(alg=4, fb=5, ams=0, fms=2, ops=[(0, 1, 28, 1, 28, 0, 4, 2, 2, 7), (3, 1, 8, 1, 26, 0, 3, 1, 2, 7),
                                                   (0, 3, 46, 1, 28, 0, 5, 2, 3, 7), (7, 1, 24, 1, 26, 0, 3, 1, 2, 7)]),
})

# ----------------------------------------------------------------------------- instruments for house 7-12
GM.PATCH.update({
    'steel':   dict(alg=4, fb=2, ams=0, fms=0, ops=[(0, 3, 30, 1, 31, 0, 12, 4, 15, 8), (0, 1, 4, 1, 31, 0, 7, 3, 15, 7),
                                                    (0, 4, 40, 1, 31, 0, 14, 5, 15, 8), (0, 2, 14, 1, 31, 0, 8, 3, 15, 7)]),
    'marimba': dict(alg=4, fb=3, ams=0, fms=0, ops=[(0, 4, 34, 1, 31, 0, 17, 0, 15, 12), (0, 1, 2, 1, 31, 0, 10, 0, 15, 9),
                                                    (0, 9, 46, 1, 31, 0, 20, 0, 15, 12), (0, 2, 14, 1, 31, 0, 12, 0, 15, 9)]),
    'clav':    dict(alg=4, fb=6, ams=0, fms=0, ops=[(0, 5, 22, 2, 31, 0, 16, 8, 10, 10), (0, 1, 6, 1, 31, 0, 12, 6, 8, 10),
                                                    (0, 3, 30, 2, 31, 0, 18, 8, 12, 10), (0, 1, 10, 1, 31, 0, 13, 6, 8, 10)]),
    'flute':   dict(alg=4, fb=5, ams=0, fms=3, ops=[(0, 1, 40, 1, 20, 0, 3, 1, 2, 7), (0, 1, 8, 1, 18, 0, 2, 1, 2, 7),
                                                    (0, 2, 60, 1, 20, 0, 4, 1, 3, 7), (0, 1, 24, 1, 18, 0, 2, 1, 2, 7)]),
    'koto':    dict(alg=4, fb=3, ams=0, fms=0, ops=[(0, 3, 30, 2, 31, 0, 14, 6, 15, 9), (0, 1, 4, 2, 31, 0, 9, 4, 15, 8),
                                                    (0, 5, 40, 2, 31, 0, 16, 6, 15, 9), (0, 2, 16, 2, 31, 0, 10, 4, 15, 8)]),
    'vox':     dict(alg=5, fb=3, ams=0, fms=3, ops=[(0, 1, 32, 1, 24, 0, 3, 1, 2, 7), (0, 1, 12, 1, 22, 0, 2, 1, 2, 7),
                                                    (0, 3, 22, 1, 22, 0, 2, 1, 2, 7), (0, 5, 30, 1, 22, 0, 2, 1, 2, 7)]),
    'celesta': dict(alg=4, fb=0, ams=0, fms=0, ops=[(0, 4, 30, 1, 31, 0, 9, 3, 15, 7), (0, 1, 8, 1, 31, 0, 6, 2, 15, 6),
                                                    (0, 8, 44, 1, 31, 0, 11, 4, 15, 7), (0, 2, 18, 1, 31, 0, 7, 2, 15, 6)]),
})

K, SN, BS, CH, LD = 0, 1, 2, 3, 4                    # FM channels: kick, snare, bass, chord, lead

class Chord:
    """bass root, the FM chord note, the two PSG chord notes, and arpeggio tones"""
    def __init__(self, root, fm, psg1, psg2, arp):
        self.root, self.fm, self.p1, self.p2, self.arp = n(root), n(fm), n(psg1), n(psg2), ns(*arp)
    def up(self, k):
        c = Chord.__new__(Chord)
        c.root, c.fm, c.p1, c.p2, c.arp = self.root + k, self.fm + k, self.p1 + k, self.p2 + k, [x + k for x in self.arp]
        return c

# ---- drums
def kick(t, st, vel=1.0, fo=0):
    t.note(K, st, 2, n('A1'), vel, bend=[6.0, 3.4, 2.2, 1.6, 1.3, 1.12, 1.04, 1.0], fo=fo)

def snare(t, st, vel=1.0, pitch='D3', fo=0, snap=True):
    t.note(SN, st, 1, n(pitch), vel, bend=[1.7, 1.3, 1.1, 1.0], fo=fo)
    if snap: t.noise(st, [0, 2, 5, 9, 13], rate=1, frame_off=fo)

def clap(t, st, vel=1.0):                            # a flam: two quick hits, the second the real one
    snare(t, st, vel * 0.7, 'E3', fo=0, snap=False)
    snare(t, st, vel, 'E3', fo=2)

def hat(t, st, vol, open_=False):
    t.noise(st, [vol + v for v in ([0, 1, 2, 3, 4, 5, 7, 9] if open_ else [0, 3, 7])], rate=0)

# breakcore edits: last half-bar of a phrase, chopped and pitched (no straight rolls)
FILLS = [
    [(8, 'k'), (9, 's', 'F#3'), (10, 's', 'A3'), (11, 'k'), (12, 's', 'D3'), (12, 's', 'E3', 3), (13, 's', 'G3'), (14, 'k'), (14, 's', 'B3', 3), (15, 's', 'D4'), (15, 's', 'F4', 3)],
    [(8, 'k'), (10, 's', 'D3'), (11, 'k'), (11, 's', 'A3', 3), (12, 's', 'E3'), (13, 'k'), (13, 's', 'C4', 3), (14, 's', 'G3'), (15, 's', 'B3'), (15, 's', 'E4', 3)],
    [(8, 's', 'A3'), (8, 's', 'G3', 3), (9, 's', 'E3'), (10, 'k'), (11, 's', 'D3'), (11, 's', 'D3', 3), (12, 'k'), (13, 's', 'F3'), (13, 's', 'A3', 2), (13, 's', 'C4', 4), (14, 'k'), (15, 's', 'E4')],
    [(8, 'k'), (8, 's', 'C4', 3), (9, 'k'), (10, 's', 'D3'), (11, 's', 'F3'), (11, 's', 'A3', 3), (12, 'k'), (12, 's', 'D4', 4), (13, 's', 'B3'), (14, 's', 'G3'), (14, 's', 'E3', 3), (15, 'k'), (15, 's', 'D3', 3)],
]

def fill(t, bar, variant):
    s = bar * 16
    for ev in FILLS[variant % len(FILLS)]:
        st, kind = ev[0], ev[1]
        fo = ev[3] if len(ev) > 3 else 0
        if kind == 'k': kick(t, s + st, 0.95, fo=fo)
        else: snare(t, s + st, 0.9, ev[2], fo=fo, snap=fo == 0)

def drums(t, bar, f, phrase_end, minute_end, variant):
    s = bar * 16
    kpat = f.get('kpat', (0, 4, 8, 12))
    fill_now = phrase_end and not minute_end and f.get('fills', True)
    dropout = f.get('dropout') and f.get('_section_last') and not minute_end
    last = 8 if (fill_now or dropout) else 16
    if f.get('kick', True):
        for st in kpat:
            if st < last and not (minute_end and st > 8): kick(t, s + st, f.get('kick_vel', 1.0) * (1.0 if st in (0, 8) else 0.95))
    if f.get('snare', True):
        for st in f.get('cpat', (4, 12)):
            if st < last:
                (clap if f.get('clap') else snare)(t, s + st, f.get('snare_vel', 1.0))
        if f.get('ghost') and not minute_end:
            for st in (7, 15) if not fill_now else (7,):
                snare(t, s + st, 0.55, 'F3', snap=False)
    hats = f.get('hats', '16')
    hv = f.get('hat_vol', 4)
    for k in range(16):
        if (minute_end or dropout) and k > 8: break
        if hats == '16':
            if k % 4 == 2 and f.get('open'): hat(t, s + k, hv - 1, True)
            else: hat(t, s + k, hv + (0 if k % 4 == 2 else 2 if k % 2 == 0 else 4))
        elif hats == '8' and k % 2 == 0: hat(t, s + k, hv + (0 if k % 4 == 2 else 3), k % 4 == 2 and f.get('open', False))
        elif hats == 'off' and k % 4 == 2: hat(t, s + k, hv, True)
    if dropout and f.get('riser'):                   # one rising wash of noise where the drums drop out
        fr = t.frame(s + 16) - t.frame(s + 8)
        t.noise(s + 8, [round(14 - 8 * i / (fr - 1)) for i in range(fr)], rate=1, white=True)
    if fill_now: fill(t, bar, variant)

# ---- bass, chords, arps, lead
def bassline(t, bar, c, style, vel=0.9, cadence=False):
    s = bar * 16
    r = c.root
    if cadence:
        t.note(BS, s, 12, r, vel); return
    pats = {
        'oct':    [(k, 2, 12 if k % 4 == 2 else 0, 1.0 if k % 4 == 2 else 0.85) for k in range(0, 16, 2)] + [(15, 1, 12, 0.7)],
        'reese':  [(0, 3, 0, 1.0), (3, 3, 0, 0.85), (6, 2, 12, 0.9), (8, 3, 0, 1.0), (11, 3, 0, 0.85), (14, 2, 7, 0.9)],
        'deep':   [(0, 3, 0, 1.0), (3, 2, 0, 0.8), (6, 2, 12, 0.95), (10, 2, 0, 0.9), (12, 1, 7, 0.75), (14, 2, 12, 0.85)],
        'garage': [(0, 3, 0, 1.0), (6, 1, 0, 0.8), (7, 2, 12, 0.95), (10, 2, 0, 0.9), (14, 2, 7, 0.85)],
        'gallop': [(b * 4 + o, 1, iv, v) for b in range(4) for o, iv, v in ((0, 0, 0.9), (2, 12, 1.0), (3, 7 if b % 2 else 12, 0.85))],
        'pulse':  [(b * 4 + 2, 2, 0, 0.85) for b in range(4)],
        'hold':   [(0, 16, 0, 0.8)],
        'funk':   [(0, 2, 0, 1.0), (2, 1, 12, 0.7), (3, 1, 0, 0.85), (6, 2, 12, 0.95), (8, 2, 0, 1.0), (10, 1, 10, 0.7),
                   (11, 1, 12, 0.8), (13, 1, 7, 0.75), (14, 2, 12, 0.9)],
        'jack':   [(0, 2, 0, 1.0), (3, 1, 0, 0.8), (4, 2, 12, 0.9), (7, 1, 0, 0.8), (8, 2, 0, 1.0), (10, 1, 3, 0.8), (11, 2, 12, 0.9), (14, 2, 10, 0.85)],
        'trop':   [(0, 3, 0, 1.0), (3, 1, 12, 0.8), (6, 2, 0, 0.9), (10, 2, 7, 0.85), (12, 4, 12, 0.9)],
        'walk':   [(0, 4, 0, 1.0), (4, 4, 7, 0.85), (8, 4, 12, 0.9), (12, 4, 7, 0.85)],
        'eighths':[(k, 2, 12 if k in (6, 14) else 0, 0.95 if k % 4 == 0 else 0.8) for k in range(0, 16, 2)],
        'sync':   [(0, 6, 0, 1.0), (10, 6, 0, 0.9)],
        'halfs':  [(0, 8, 0, 0.9), (8, 8, 7, 0.85)],
        'roll':   [(b * 4 + o, 1, 0, v) for b in range(4) for o, v in ((1, 0.8), (2, 0.95), (3, 0.85))],
        'electro':[(0, 1, 0, 1.0), (2, 1, 12, 0.85), (3, 1, 0, 0.9), (6, 1, 12, 0.9), (7, 1, 0, 0.85), (10, 2, 0, 1.0), (12, 1, 12, 0.85), (14, 1, 10, 0.85)],
    }
    for st, ln, iv, v in pats[style]:
        t.note(BS, s + st, ln, r + iv, vel * v)

def chords(t, bar, c, f, cadence, lead_on):
    s = bar * 16
    mode = f.get('chords')
    if mode:
        v = f.get('chord_vel', 0.72)
        if cadence or mode == 'pad':
            t.note(CH, s, 16, c.fm, v)
        else:
            gl = f.get('gate_len', 2)
            for st in mode:
                t.note(CH, s + st, gl if st + gl <= 16 else 16 - st, c.fm, v)
    if f.get('psg_chords', True):
        pv = f.get('psg_vol', 12)
        t.held(1, s, 16, c.p1, pv, release=2)
        if not lead_on or f.get('second') is None:
            t.held(2, s, 16, c.p2, pv + 1, release=2)

def arpeggio(t, bar, c, f):
    a = f.get('arp')
    if not a: return
    s = bar * 16
    pat, vol, oct_ = a
    tones = [x + 12 * oct_ for x in c.arp]
    rate = f.get('arp_rate', 1)                       # 1: 16ths, 2: 8ths, 4: quarters
    env = [vol + d for d in f.get('arp_env', (0, 1, 2, 3, 5))]
    for j, k in enumerate(range(0, 16, rate)):
        t.tone(0, s + k, tones[pat[(k if rate == 1 else j) % len(pat)] % len(tones)], env)

def lead(t, bar, mel_bar, f, shift):
    s = bar * 16
    vel = f.get('lead_vel', 0.8)
    oct_ = 12 * f.get('lead_oct', 0)
    for st, nm, ln in mel_bar:
        note = n(nm) + shift + oct_
        t.note(LD, s + st, ln, note, vel)
        sec = f.get('second')
        if sec == 'echo':
            t.held(2, s + st + 3, ln, note + 12 * f.get('echo_oct', 0), f.get('echo_vol', 11), decay_every=5, release=2)
        elif sec == 'harm':
            t.held(2, s + st, ln, note - f.get('harm', 3), f.get('harm_vol', 11), decay_every=7, release=2)

def lead_stack(t, bar, mel_bar, f, shift, c):
    """the theme as chords: every melody note on top of three notes of the chord playing under it, in the
    same rhythm - the lead on FM 5, the next chord note down on FM 4, the two below that on PSG 1 and 2.
    A chord note closer than a minor third under the melody is skipped, so nothing rubs."""
    s = bar * 16
    vel = f.get('lead_vel', 0.8)
    pcs = {x % 12 for x in c.arp[:3]}
    pv = f.get('stack_psg', 11)
    for st, nm, ln in mel_bar:
        top = n(nm) + shift + 12 * f.get('lead_oct', 0)
        v, x = [], top - 3
        while len(v) < 3:
            if x % 12 in pcs: v.append(x)
            x -= 1
        t.note(LD, s + st, ln, top, vel)
        t.note(CH, s + st, ln, v[0], vel * f.get('stack_vel', 0.8))
        t.held(1, s + st, ln, v[1], pv, decay_every=7, release=2)
        t.held(2, s + st, ln, v[2], pv + 1, decay_every=7, release=2)

def render(t, plan, progs, mels, bars_per_min, shift_from_bar=None, shift=0):
    """plan: (first bar, last bar + 1, flags). Every minute's last bar is a cadence (held chord, clean end);
    every other phrase ends in a breakcore edit."""
    variant = 0
    for b0, b1, f in plan:
        for bar in range(b0, b1):
            k = shift if (shift_from_bar is not None and bar >= shift_from_bar) else 0
            prog = progs[f['prog']]
            rel = bar - b0
            c = prog[rel % len(prog)].up(k)
            minute_end = (bar + 1) % bars_per_min == 0
            phrase_end = (rel + 1) % f.get('phrase', 8) == 0 or bar + 1 == b1
            if phrase_end and not minute_end: variant += 1
            if f.get('drums', True): drums(t, bar, dict(f, _section_last=bar + 1 == b1), phrase_end, minute_end, variant)
            if rel == 0 and f.get('crash', True) and f.get('kick', True): t.noise(bar * 16, [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14], rate=0)
            if f.get('bass'): bassline(t, bar, c, f['bass'], f.get('bass_vel', 0.72 if f['bass'] != 'reese' else 0.66), minute_end)
            mb = None
            if f.get('mel'):
                m = mels[f['mel']]
                mb = m[(rel + f.get('mel_start', 0)) % len(m)]
                if minute_end: mb = [(0, f.get('end_note', m[0][0][1]), 12)]
            elif minute_end and f.get('end_note'):
                mb = [(0, f['end_note'], 12)]
            chords(t, bar, c, f, minute_end, mb is not None)
            if not minute_end: arpeggio(t, bar, c, f)
            if mb: (lead_stack(t, bar, mb, f, k, c) if f.get('stack') else lead(t, bar, mb, f, k))

# Every song is a full 4 minutes (the play timer goes up to 4). NP_SHORT=1 writes only the first 3 minutes,
# looping into minute 3, should the ROM ever need the space.
SHORT = os.environ.get('NP_SHORT') == '1'

def song(title, sp, bars, patches, pan=None):
    t = Track(title, sp, bars * 3 // 4, bars // 2) if SHORT else Track(title, sp, bars, 0)
    t.instrument(K, 0, 'kick2'); t.instrument(SN, 0, 'snare2')
    for ch, name in patches.items():
        if isinstance(name, str): t.instrument(ch, 0, name)
        else:
            for bar, nm in name: t.instrument(ch, bar * 16, nm)
    if pan: t.pan = pan
    return t

def P(base, **k):
    d = dict(base); d.update(k); return d

# ----------------------------------------------------------------------------- the six house songs
def h_zero_g_break():
    """Space house, F# minor (G# minor for the last minute), 128 BPM. Bell lead, octave bass, choir pads."""
    t = song('ZERO-G BREAK', SP_128, 128, {BS: 'bass', CH: [(0, 'choir'), (8, 'piano'), (64, 'choir'), (72, 'piano')], LD: 'gbell'})
    A = [Chord('F#1', 'C#5', 'F#4', 'A4', ['F#5', 'A5', 'C#6', 'E6']), Chord('D2', 'A4', 'D5', 'F#4', ['D5', 'F#5', 'A5', 'C#6']),
         Chord('A1', 'C#5', 'E4', 'A4', ['A5', 'C#6', 'E6', 'G#6']), Chord('E2', 'B4', 'E4', 'G#4', ['E5', 'G#5', 'B5', 'D6'])]
    B = [Chord('B1', 'D5', 'F#4', 'B4', ['B5', 'D6', 'F#6', 'A6']), Chord('D2', 'A4', 'D5', 'F#4', ['D5', 'F#5', 'A5', 'C#6']),
         Chord('F#1', 'C#5', 'F#4', 'A4', ['F#5', 'A5', 'C#6', 'E6']), Chord('C#2', 'G#4', 'C#5', 'F4', ['C#6', 'F6', 'G#6', 'C#7'])]
    MA = [[(0, 'C#6', 3), (3, 'F#6', 3), (6, 'E6', 2), (8, 'C#6', 4), (12, 'A5', 2), (14, 'B5', 2)],
          [(0, 'A5', 3), (3, 'D6', 3), (6, 'C#6', 2), (8, 'A5', 4), (12, 'F#5', 4)],
          [(0, 'E6', 3), (3, 'C#6', 3), (6, 'A5', 2), (8, 'E6', 2), (10, 'F#6', 2), (12, 'E6', 2), (14, 'C#6', 2)],
          [(0, 'B5', 6), (6, 'G#5', 2), (8, 'E5', 8)],
          [(0, 'C#6', 3), (3, 'F#6', 3), (6, 'G#6', 2), (8, 'A6', 4), (12, 'G#6', 2), (14, 'F#6', 2)],
          [(0, 'F#6', 3), (3, 'D6', 3), (6, 'A5', 2), (8, 'D6', 4), (12, 'E6', 4)],
          [(0, 'C#6', 2), (2, 'E6', 2), (4, 'A6', 4), (8, 'G#6', 2), (10, 'E6', 2), (12, 'C#6', 2), (14, 'E6', 2)],
          [(0, 'G#6', 8), (8, 'B6', 4), (12, 'E6', 4)]]
    MB = [[(0, 'D6', 4), (4, 'F#6', 4), (8, 'B6', 4), (12, 'A6', 4)], [(0, 'F#6', 4), (4, 'A6', 4), (8, 'F#6', 4), (12, 'E6', 4)],
          [(0, 'C#6', 4), (4, 'F#6', 4), (8, 'A6', 4), (12, 'G#6', 4)], [(0, 'G#6', 8), (8, 'F6', 4), (12, 'C#6', 4)]]
    STAB = [0, 3, 6, 10, 12]
    ARP = ([0, 1, 2, 1, 2, 3, 2, 1], 11, 0)
    # steady drums: 8th hats (closed on the beat, open on the off-beat), no ghost snares
    # no breakcore fills: their rapid pitched snare chops came out as clicking on the chip
    b = dict(bass='oct', chords=STAB, hats='8', open=True, fills=False, end_note='F#6', second='echo')
    plan = [
        (0, 8, P(b, prog='A', chords='pad', crash=False)),
        (8, 16, P(b, prog='A', arp=([0, 1, 2, 1], 12, 0))),
        (16, 32, P(b, prog='A', mel='A', arp=ARP)),
        (32, 48, P(b, prog='B', mel='B', arp=ARP, second='harm', harm=5)),
        (48, 64, P(b, prog='A', mel='A', arp=ARP)),
        (64, 72, P(b, prog='B', kick=False, snare=False, hats='8', bass='hold', chords='pad', mel='B', arp=([0, 1, 2, 3], 11, 1), crash=False, fills=False)),
        (72, 80, P(b, prog='A', kpat=(0, 8), hats='8', arp=ARP, mel='A', mel_start=4, lead_vel=0.75)),
        (80, 96, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
        (96, 112, P(b, prog='B', mel='B', arp=ARP)),
        (112, 128, P(b, prog='A', mel='A', arp=ARP)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 32, 96, 2)
    return t

def h_black_hole_pocket():
    """Dark tech-house, C# minor (D# minor for the last minute), 128 BPM. Rolling reese bass, choir pad,
    a sparse glass-bell motif, busy percussion."""
    t = song('BLACK HOLE POCKET', SP_128, 128, {BS: 'reese', CH: 'choir', LD: 'gbell'})
    A = [Chord('C#2', 'E5', 'G#4', 'B4', ['C#5', 'E5', 'G#5', 'B5']), Chord('C#2', 'E5', 'G#4', 'B4', ['C#5', 'E5', 'G#5', 'C#6']),
         Chord('A1', 'E5', 'A4', 'C#5', ['A4', 'C#5', 'E5', 'G#5']), Chord('B1', 'D#5', 'F#4', 'B4', ['B4', 'D#5', 'F#5', 'A5'])]
    B = [Chord('F#1', 'A4', 'C#5', 'F#4', ['F#5', 'A5', 'C#6', 'E6']), Chord('A1', 'E5', 'A4', 'C#5', ['A5', 'C#6', 'E6', 'G#6']),
         Chord('C#2', 'E5', 'G#4', 'B4', ['C#6', 'E6', 'G#6', 'B6']), Chord('G#1', 'C5', 'D#5', 'G#4', ['G#5', 'C6', 'D#6', 'G#6'])]
    MA = [[(0, 'G#5', 2), (3, 'C#6', 2), (6, 'E6', 2), (10, 'D#6', 2), (12, 'C#6', 4)],
          [(0, 'G#5', 2), (3, 'C#6', 2), (6, 'G#6', 4), (12, 'F#6', 2), (14, 'E6', 2)],
          [(0, 'E6', 4), (6, 'C#6', 2), (8, 'A5', 4), (12, 'B5', 4)],
          [(0, 'D#6', 6), (6, 'F#6', 2), (8, 'B5', 8)],
          [(0, 'G#5', 2), (3, 'C#6', 2), (6, 'E6', 2), (10, 'G#6', 2), (12, 'B6', 4)],
          [(0, 'G#6', 4), (4, 'E6', 2), (6, 'C#6', 2), (8, 'E6', 4), (12, 'D#6', 4)],
          [(0, 'C#6', 4), (4, 'E6', 4), (8, 'A6', 4), (12, 'G#6', 4)],
          [(0, 'F#6', 8), (8, 'D#6', 8)]]
    MB = [[(0, 'A6', 6), (6, 'F#6', 2), (8, 'C#6', 8)], [(0, 'E6', 6), (6, 'C#6', 2), (8, 'A5', 8)],
          [(0, 'G#6', 6), (6, 'E6', 2), (8, 'C#6', 8)], [(0, 'G#5', 4), (4, 'C6', 4), (8, 'D#6', 8)]]
    ARP = ([0, 2, 1, 3, 2, 1], 12, 1)
    # steady drums: 8th hats (closed on the beat, open on the off-beat), no ghost snares or extra kicks
    b = dict(bass='reese', chords='pad', chord_vel=0.7, hats='8', open=True, end_note='C#6', second='echo', echo_oct=1, hat_vol=3)
    # clean drums: 8th hats, one snare on 2 and 4, no fills, flams or ghost snares (16ths clicked on the chip)
    b.update(hats='8', fills=False)
    plan = [
        (0, 8, P(b, prog='A', crash=False)),
        (8, 16, P(b, prog='A', arp=([0, 1, 2, 3], 12, 1))),
        (16, 32, P(b, prog='A', mel='A', arp=ARP)),
        (32, 48, P(b, prog='B', mel='B', arp=ARP)),
        (48, 64, P(b, prog='A', mel='A', arp=ARP)),
        (64, 72, P(b, prog='B', kick=False, hats='off', bass='hold', mel='B', crash=False, fills=False)),
        (72, 80, P(b, prog='A', kpat=(0, 8), arp=ARP, mel='A', lead_vel=0.75)),
        (80, 96, P(b, prog='A', mel='A', arp=ARP)),
        (96, 112, P(b, prog='B', mel='B', arp=ARP)),
        (112, 128, P(b, prog='A', mel='A', arp=ARP)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 32, 96, 2)
    return t

def h_orbit_shot():
    """Uplifting house, G minor (A minor for the last minute), 128 BPM. Gm Eb Bb F. Piano stabs, a warm
    square lead with a harmony, bell arpeggios, octave bass."""
    t = song('ORBIT SHOT', SP_128, 128, {BS: 'bass', CH: [(0, 'piano'), (64, 'choir'), (72, 'piano')], LD: 'wlead'})
    A = [Chord('G1', 'A#4', 'D5', 'G4', ['G5', 'A#5', 'D6', 'F6']), Chord('D#2', 'G4', 'A#4', 'D#5', ['D#5', 'G5', 'A#5', 'D6']),
         Chord('A#1', 'F5', 'A#4', 'D5', ['A#5', 'D6', 'F6', 'A6']), Chord('F1', 'C5', 'A4', 'F4', ['F5', 'A5', 'C6', 'E6'])]
    B = [Chord('C2', 'G4', 'C5', 'D#5', ['C5', 'D#5', 'G5', 'A#5']), Chord('D#2', 'G4', 'A#4', 'D#5', ['D#5', 'G5', 'A#5', 'D6']),
         Chord('A#1', 'F5', 'A#4', 'D5', ['A#5', 'D6', 'F6', 'A6']), Chord('F1', 'C5', 'A4', 'F4', ['F5', 'A5', 'C6', 'F6'])]
    MA = [[(0, 'D6', 2), (2, 'G6', 2), (4, 'F6', 2), (6, 'D6', 2), (8, 'A#5', 4), (12, 'C6', 2), (14, 'D6', 2)],
          [(0, 'D#6', 2), (2, 'G6', 2), (4, 'F6', 2), (6, 'D#6', 2), (8, 'A#5', 4), (12, 'G5', 4)],
          [(0, 'F6', 2), (2, 'A#6', 2), (4, 'A6', 2), (6, 'F6', 2), (8, 'D6', 4), (12, 'F6', 2), (14, 'G6', 2)],
          [(0, 'A6', 6), (6, 'G6', 2), (8, 'F6', 4), (12, 'C6', 4)],
          [(0, 'D6', 2), (2, 'G6', 2), (4, 'A#6', 2), (6, 'A6', 2), (8, 'G6', 4), (12, 'F6', 2), (14, 'G6', 2)],
          [(0, 'A#6', 4), (4, 'G6', 2), (6, 'D#6', 2), (8, 'G6', 4), (12, 'A#6', 4)],
          [(0, 'A#6', 2), (2, 'A6', 2), (4, 'F6', 2), (6, 'D6', 2), (8, 'F6', 4), (12, 'A6', 4)],
          [(0, 'G6', 8), (8, 'F6', 4), (12, 'A6', 4)]]
    MB = [[(0, 'G6', 4), (4, 'D#6', 4), (8, 'C6', 8)], [(0, 'A#6', 4), (4, 'G6', 4), (8, 'D#6', 8)],
          [(0, 'F6', 4), (4, 'D6', 4), (8, 'A#5', 8)], [(0, 'A5', 4), (4, 'C6', 4), (8, 'F6', 8)]]
    STAB = [2, 6, 10, 13, 14]
    ARP = ([0, 1, 2, 3, 2, 1, 2, 3], 11, 0)
    b = dict(bass='oct', chords=STAB, open=True, end_note='G6', second='harm', harm=3)
    # clean drums: 8th hats, one snare on 2 and 4, no fills, flams or ghost snares (16ths clicked on the chip)
    b.update(hats='8', fills=False)
    plan = [
        (0, 8, P(b, prog='A', crash=False, arp=([0, 1, 2, 1], 12, 0))),
        (8, 16, P(b, prog='A', arp=ARP)),
        (16, 32, P(b, prog='A', mel='A', arp=ARP)),
        (32, 48, P(b, prog='B', mel='B', arp=ARP, second='echo', echo_oct=1)),
        (48, 64, P(b, prog='A', mel='A', arp=ARP)),
        (64, 72, P(b, prog='B', kick=False, hats='8', bass='hold', chords='pad', mel='B', arp=([0, 1, 2, 3], 11, 1), crash=False, fills=False, snare=False)),
        (72, 80, P(b, prog='A', kpat=(0, 8), arp=ARP, mel='A', lead_vel=0.75)),
        (80, 96, P(b, prog='A', mel='A', arp=ARP)),
        (96, 112, P(b, prog='B', mel='B', arp=ARP, second='echo', echo_oct=1)),
        (112, 128, P(b, prog='A', mel='A', arp=ARP)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 32, 96, 2)
    return t

def h_nebula_cushion():
    """Deep house, E minor (F# minor for the last minute), 112 BPM (28 bars a minute, 4-bar phrases).
    Em9 Cmaj7 Am9 B7 / G D C B7. Choir chords, deep bass, glass-bell tune with an echo."""
    t = song('NEBULA CUSHION', SP_112, 112, {BS: 'bass', CH: 'choir', LD: 'gbell'})
    A = [Chord('E2', 'G4', 'D5', 'F#5', ['E5', 'G5', 'B5', 'D6', 'F#6']), Chord('C2', 'G4', 'B4', 'E5', ['C5', 'E5', 'G5', 'B5']),
         Chord('A1', 'G4', 'C5', 'B4', ['A5', 'C6', 'E6', 'G6', 'B6']), Chord('B1', 'A4', 'D#5', 'F#4', ['B5', 'D#6', 'F#6', 'A6'])]
    B = [Chord('G1', 'F#4', 'B4', 'D5', ['G5', 'B5', 'D6', 'F#6']), Chord('D2', 'F#4', 'A4', 'D5', ['D5', 'F#5', 'A5', 'C#6']),
         Chord('C2', 'G4', 'B4', 'E5', ['C5', 'E5', 'G5', 'B5']), Chord('B1', 'A4', 'D#5', 'F#4', ['B5', 'D#6', 'F#6', 'A6'])]
    MA = [[(0, 'B5', 4), (6, 'G5', 2), (8, 'F#5', 4), (12, 'E5', 4)], [(2, 'G5', 2), (4, 'B5', 2), (6, 'D6', 6), (12, 'B5', 4)],
          [(0, 'C6', 4), (6, 'B5', 2), (8, 'A5', 4), (12, 'G5', 2), (14, 'A5', 2)], [(0, 'F#5', 8), (8, 'D#5', 4), (12, 'F#5', 4)],
          [(0, 'B5', 4), (6, 'E6', 2), (8, 'D6', 4), (12, 'B5', 4)], [(2, 'G5', 2), (4, 'B5', 2), (6, 'E6', 6), (12, 'D6', 4)],
          [(0, 'E6', 4), (6, 'D6', 2), (8, 'C6', 4), (12, 'B5', 2), (14, 'A5', 2)], [(0, 'B5', 12), (12, 'F#5', 4)]]
    MB = [[(0, 'D6', 6), (6, 'B5', 2), (8, 'A5', 4), (12, 'B5', 4)], [(0, 'A5', 6), (6, 'F#5', 2), (8, 'D5', 4), (12, 'F#5', 4)],
          [(0, 'G5', 6), (6, 'E5', 2), (8, 'B5', 8)], [(0, 'A5', 4), (4, 'F#5', 4), (8, 'D#5', 8)]]
    ARP = ([0, 2, 1, 3, 2, 4], 12, 0)
    b = dict(bass='deep', chords='pad', chord_vel=0.7, hats='off', open=True, phrase=4, end_note='B5',
             second='echo', echo_oct=1, hat_vol=3)
    # clean drums: 8th hats, one snare on 2 and 4, no fills, flams or ghost snares (16ths clicked on the chip)
    b.update(hats='8', fills=False)
    plan = [
        (0, 4, P(b, prog='A', crash=False)),
        (4, 12, P(b, prog='A', hats='8', arp=([0, 1, 2, 3], 13, 0))),
        (12, 28, P(b, prog='A', mel='A', hats='8')),
        (28, 36, P(b, prog='B', mel='B', hats='8', arp=ARP)),
        (36, 44, P(b, prog='A', mel='A', hats='8', arp=ARP, second='harm', harm=4)),
        (44, 48, P(b, prog='A', kick=False, hats='8', arp=ARP, crash=False)),
        (48, 56, P(b, prog='B', mel='B', hats='8', arp=ARP)),
        (56, 64, P(b, prog='A', kick=False, snare=False, hats='8', bass='hold', mel='A', arp=([0, 1, 2, 3, 4, 3], 12, 0), crash=False, fills=False)),
        (64, 68, P(b, prog='A', kpat=(0, 8), hats='8', arp=ARP)),
        (68, 84, P(b, prog='A', mel='A', hats='8', arp=ARP)),
        (84, 92, P(b, prog='A', mel='A', hats='8', arp=ARP, second='harm', harm=4)),
        (92, 100, P(b, prog='B', mel='B', hats='8', arp=ARP)),
        (100, 112, P(b, prog='A', mel='A', mel_start=4, hats='8', arp=ARP)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 28, 84, 2)
    return t

def h_comet_spin():
    """UK garage / 2-step, D minor (E minor for the last minute), 128 BPM on a swung grid. Dm Bb F C /
    Gm Bb Dm A. Skippy 2-step kicks, a growling reese bass, swung piano chops, a bell lead."""
    t = song('COMET SPIN', SP_128_SWING, 128, {BS: 'reese', CH: [(0, 'piano'), (64, 'choir'), (72, 'piano')], LD: 'gbell'})
    A = [Chord('D2', 'A4', 'D5', 'F4', ['D5', 'F5', 'A5', 'C6']), Chord('A#1', 'F4', 'A#4', 'D5', ['A#4', 'D5', 'F5', 'A5']),
         Chord('F1', 'C5', 'F4', 'A4', ['F5', 'A5', 'C6', 'E6']), Chord('C2', 'G4', 'C5', 'E4', ['C5', 'E5', 'G5', 'A#5'])]
    B = [Chord('G1', 'D5', 'G4', 'A#4', ['G5', 'A#5', 'D6', 'F6']), Chord('A#1', 'F4', 'A#4', 'D5', ['A#4', 'D5', 'F5', 'A5']),
         Chord('D2', 'A4', 'D5', 'F4', ['D5', 'F5', 'A5', 'D6']), Chord('A1', 'E5', 'A4', 'C#5', ['A5', 'C#6', 'E6', 'G6'])]
    MA = [[(0, 'A5', 2), (2, 'F5', 1), (3, 'A5', 3), (6, 'C6', 2), (8, 'D6', 4), (12, 'C6', 2), (14, 'A5', 2)],
          [(0, 'D6', 4), (4, 'A#5', 2), (6, 'F5', 2), (8, 'A#5', 6), (14, 'C6', 2)],
          [(0, 'C6', 2), (2, 'A5', 1), (3, 'C6', 3), (6, 'F6', 2), (8, 'E6', 4), (12, 'C6', 4)],
          [(0, 'E6', 6), (6, 'C6', 2), (8, 'G5', 4), (12, 'A5', 4)],
          [(0, 'A5', 2), (2, 'F5', 1), (3, 'A5', 3), (6, 'D6', 2), (8, 'E6', 2), (10, 'F6', 2), (12, 'E6', 2), (14, 'D6', 2)],
          [(0, 'D6', 6), (6, 'F6', 2), (8, 'D6', 4), (12, 'A#5', 4)],
          [(0, 'F6', 4), (4, 'C6', 2), (6, 'A5', 2), (8, 'C6', 4), (12, 'F6', 4)],
          [(0, 'E6', 8), (8, 'G6', 8)]]
    MB = [[(0, 'D6', 4), (4, 'A#5', 2), (6, 'G5', 2), (8, 'A#5', 8)], [(0, 'F6', 4), (4, 'D6', 2), (6, 'A#5', 2), (8, 'F5', 8)],
          [(0, 'A5', 6), (6, 'F5', 2), (8, 'D6', 8)], [(0, 'E6', 4), (4, 'C#6', 4), (8, 'A5', 8)]]
    STAB = [2, 5, 7, 10, 13]
    ARP = ([0, 2, 1, 3], 12, 1)
    TWO = (0, 10)
    b = dict(bass='garage', kpat=TWO, chords=STAB, hats='8', hat_vol=3, end_note='D6', second='echo', echo_oct=1)
    # clean drums: 8th hats, one snare on 2 and 4, no fills, flams or ghost snares (16ths clicked on the chip)
    b.update(hats='8', fills=False)
    plan = [
        (0, 8, P(b, prog='A', crash=False)),
        (8, 16, P(b, prog='A', kpat=(0, 7, 10), arp=([0, 1, 2, 1], 13, 0))),
        (16, 32, P(b, prog='A', mel='A', arp=ARP)),
        (32, 48, P(b, prog='B', mel='B', kpat=(0, 7, 10), arp=ARP)),
        (48, 64, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
        (64, 72, P(b, prog='A', kick=False, hats='8', bass='hold', chords='pad', mel='A', lead_vel=0.75, arp=([0, 1, 2, 3, 2, 1], 12, 0), crash=False, fills=False, snare=False)),
        (72, 80, P(b, prog='B', kpat=(0, 10), arp=ARP)),
        (80, 96, P(b, prog='A', mel='A', arp=ARP, kpat=(0, 7, 10), second='harm', harm=3)),
        (96, 112, P(b, prog='B', mel='B', arp=ARP, kpat=(0, 7, 10))),
        (112, 128, P(b, prog='A', mel='A', arp=ARP)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 32, 96, 2)
    return t

def h_starlight_rack():
    """Euphoric house, A major (B major for the last minute), 128 BPM. A E F#m D / Bm D A E. A big
    supersaw-style lead, choir chords, galloping bass, bell arpeggios."""
    t = song('STARLIGHT RACK', SP_128, 128, {BS: 'bass', CH: 'choir', LD: 'saw'})
    A = [Chord('A1', 'C#5', 'E4', 'A4', ['A5', 'C#6', 'E6', 'G#6']), Chord('E2', 'B4', 'E4', 'G#4', ['E5', 'G#5', 'B5', 'D#6']),
         Chord('F#1', 'C#5', 'F#4', 'A4', ['F#5', 'A5', 'C#6', 'E6']), Chord('D2', 'A4', 'D5', 'F#4', ['D5', 'F#5', 'A5', 'C#6'])]
    B = [Chord('B1', 'D5', 'F#4', 'B4', ['B5', 'D6', 'F#6', 'A6']), Chord('D2', 'A4', 'D5', 'F#4', ['D5', 'F#5', 'A5', 'C#6']),
         Chord('A1', 'C#5', 'E4', 'A4', ['A5', 'C#6', 'E6', 'G#6']), Chord('E2', 'B4', 'E4', 'G#4', ['E5', 'G#5', 'B5', 'D6'])]
    MA = [[(0, 'E6', 2), (2, 'A6', 2), (4, 'G#6', 2), (6, 'E6', 2), (8, 'C#6', 4), (12, 'E6', 2), (14, 'F#6', 2)],
          [(0, 'G#6', 2), (2, 'B6', 2), (4, 'A6', 2), (6, 'G#6', 2), (8, 'E6', 4), (12, 'B5', 4)],
          [(0, 'F#6', 2), (2, 'A6', 2), (4, 'G#6', 2), (6, 'F#6', 2), (8, 'C#6', 4), (12, 'E6', 2), (14, 'F#6', 2)],
          [(0, 'A6', 6), (6, 'F#6', 2), (8, 'D6', 8)],
          [(0, 'E6', 2), (2, 'A6', 2), (4, 'B6', 2), (6, 'C#7', 2), (8, 'B6', 4), (12, 'A6', 2), (14, 'G#6', 2)],
          [(0, 'G#6', 4), (4, 'E6', 2), (6, 'B5', 2), (8, 'E6', 4), (12, 'G#6', 4)],
          [(0, 'A6', 4), (4, 'F#6', 2), (6, 'C#6', 2), (8, 'F#6', 4), (12, 'A6', 4)],
          [(0, 'F#6', 8), (8, 'E6', 4), (12, 'A6', 4)]]
    MB = [[(0, 'F#6', 4), (4, 'D6', 4), (8, 'B5', 8)], [(0, 'A6', 4), (4, 'F#6', 4), (8, 'D6', 8)],
          [(0, 'E6', 4), (4, 'C#6', 4), (8, 'A5', 8)], [(0, 'G#5', 4), (4, 'B5', 4), (8, 'E6', 8)]]
    ARP = ([0, 1, 2, 3, 2, 1], 11, 1)
    b = dict(bass='gallop', chords='pad', chord_vel=0.7, open=True, end_note='A5', second='echo', echo_oct=1)
    # clean drums: 8th hats, one snare on 2 and 4, no fills, flams or ghost snares (16ths clicked on the chip)
    b.update(hats='8', fills=False)
    plan = [
        (0, 8, P(b, prog='A', bass='pulse', crash=False, arp=([0, 1, 2, 3], 12, 0))),
        (8, 16, P(b, prog='A', arp=ARP)),
        (16, 32, P(b, prog='A', mel='A', arp=ARP, lead_vel=0.8)),
        (32, 48, P(b, prog='B', mel='B', arp=ARP, second='harm', harm=3)),
        (48, 64, P(b, prog='A', mel='A', arp=ARP)),
        (64, 72, P(b, prog='B', kick=False, snare=False, hats='8', bass='hold', mel='B', lead_vel=0.7, arp=([0, 1, 2, 3], 11, 1), crash=False, fills=False)),
        (72, 80, P(b, prog='A', kpat=(0, 8), arp=ARP)),
        (80, 96, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
        (96, 112, P(b, prog='B', mel='B', arp=ARP)),
        (112, 128, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 32, 96, 2)
    return t

# ----------------------------------------------------------------------------- house 7-12: new instruments
CLEAN = dict(hats='8', fills=False)          # the drums the player liked: 8th hats, snare on 2 and 4, no fills

def h_island_break():
    """Tropical house, F major (G major for the last minute), 112 BPM (28 bars a minute, 4-bar phrases).
    F C Dm Bb / Gm Bb F C. A steel-drum lead, marimba chords skanking on the off-beats, a bouncy bass."""
    t = song('ISLAND BREAK', SP_112, 112, {BS: 'bass', CH: [(0, 'marimba'), (56, 'dpad'), (64, 'marimba')], LD: 'steel'})
    A = [Chord('F1', 'C5', 'F4', 'A4', ['F5', 'A5', 'C6', 'A5']), Chord('C2', 'G4', 'C5', 'E4', ['C5', 'E5', 'G5', 'E5']),
         Chord('D2', 'A4', 'D5', 'F4', ['D5', 'F5', 'A5', 'F5']), Chord('A#1', 'F4', 'A#4', 'D5', ['A#4', 'D5', 'F5', 'D5'])]
    B = [Chord('G1', 'D5', 'G4', 'A#4', ['G5', 'A#5', 'D6', 'A#5']), Chord('A#1', 'F4', 'A#4', 'D5', ['A#4', 'D5', 'F5', 'D5']),
         Chord('F1', 'C5', 'F4', 'A4', ['F5', 'A5', 'C6', 'A5']), Chord('C2', 'G4', 'C5', 'E4', ['C5', 'E5', 'G5', 'E5'])]
    MA = [[(0, 'A5', 2), (2, 'C6', 2), (4, 'F6', 3), (7, 'E6', 1), (8, 'C6', 4), (12, 'A5', 2), (14, 'C6', 2)],
          [(0, 'G5', 2), (2, 'C6', 2), (4, 'E6', 3), (7, 'D6', 1), (8, 'C6', 4), (12, 'G5', 4)],
          [(0, 'F5', 2), (2, 'A5', 2), (4, 'D6', 3), (7, 'C6', 1), (8, 'A5', 4), (12, 'D6', 2), (14, 'E6', 2)],
          [(0, 'F6', 6), (6, 'D6', 2), (8, 'A#5', 8)],
          [(0, 'A5', 2), (2, 'C6', 2), (4, 'F6', 3), (7, 'G6', 1), (8, 'A6', 4), (12, 'G6', 2), (14, 'F6', 2)],
          [(0, 'E6', 4), (4, 'G6', 2), (6, 'E6', 2), (8, 'C6', 4), (12, 'E6', 4)],
          [(0, 'D6', 2), (2, 'F6', 2), (4, 'A6', 3), (7, 'G6', 1), (8, 'F6', 4), (12, 'E6', 2), (14, 'D6', 2)],
          [(0, 'D6', 8), (8, 'C6', 8)]]
    MB = [[(0, 'D6', 4), (4, 'G6', 4), (8, 'F6', 4), (12, 'D6', 4)], [(0, 'F6', 4), (4, 'D6', 4), (8, 'A#5', 8)],
          [(0, 'C6', 4), (4, 'F6', 4), (8, 'A6', 4), (12, 'G6', 4)], [(0, 'E6', 8), (8, 'G6', 8)]]
    SKANK = [2, 6, 10, 14]
    ARP = ([0, 1, 2, 3], 12, 1)
    b = P(CLEAN, bass='trop', chords=SKANK, chord_vel=0.8, open=True, phrase=4, end_note='F6', second='echo', echo_oct=1)
    plan = [
        (0, 4, P(b, prog='A', crash=False)),
        (4, 12, P(b, prog='A', arp=([0, 1, 2, 1], 13, 0), dropout=True)),
        (12, 28, P(b, prog='A', mel='A', arp=ARP)),
        (28, 36, P(b, prog='B', mel='B', arp=ARP, second='harm', harm=4)),
        (36, 48, P(b, prog='A', mel='A', arp=ARP)),
        (48, 56, P(b, prog='B', mel='B', arp=ARP, second='harm', harm=4)),
        (56, 64, P(b, prog='A', kick=False, snare=False, bass='hold', chords='pad', mel='A', lead_vel=0.75, arp=([0, 1, 2, 3], 12, 1), crash=False)),
        (64, 68, P(b, prog='A', kpat=(0, 8), arp=ARP, dropout=True)),
        (68, 84, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
        (84, 92, P(b, prog='B', mel='B', arp=ARP)),
        (92, 112, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 28, 84, 2)
    return t

def h_jack_the_rack():
    """Chicago jack house, Bb minor (C minor for the last minute), 128 BPM. Bbm Bbm Gb Ab / Ebm Gb Bbm F.
    A jacking organ bass, funky clavinet chords, punchy brass riffs."""
    t = song('JACK THE RACK', SP_128, 128, {BS: 'organ', CH: [(0, 'clav'), (64, 'strings'), (72, 'clav')], LD: 'brass'})
    A = [Chord('A#1', 'C#5', 'F4', 'G#4', ['A#4', 'C#5', 'F5', 'G#5']), Chord('A#1', 'C#5', 'F4', 'G#4', ['A#4', 'C#5', 'F5', 'A#5']),
         Chord('F#1', 'A#4', 'C#5', 'F4', ['F#4', 'A#4', 'C#5', 'F5']), Chord('G#1', 'C5', 'D#5', 'G4', ['G#4', 'C5', 'D#5', 'G5'])]
    B = [Chord('D#2', 'F#4', 'A#4', 'C#5', ['D#5', 'F#5', 'A#5', 'C#6']), Chord('F#1', 'A#4', 'C#5', 'F4', ['F#4', 'A#4', 'C#5', 'F5']),
         Chord('A#1', 'C#5', 'F4', 'G#4', ['A#4', 'C#5', 'F5', 'G#5']), Chord('F1', 'A4', 'C5', 'D#5', ['F5', 'A5', 'C6', 'D#6'])]
    MA = [[(0, 'F5', 1), (2, 'F5', 1), (3, 'G#5', 2), (6, 'A#5', 2), (8, 'C#6', 2), (10, 'A#5', 2), (12, 'G#5', 2), (14, 'F5', 2)],
          [(0, 'F5', 1), (2, 'F5', 1), (3, 'G#5', 2), (6, 'C#6', 2), (8, 'D#6', 4), (12, 'C#6', 4)],
          [(0, 'A#5', 2), (2, 'C#6', 2), (4, 'D#6', 2), (6, 'C#6', 2), (8, 'A#5', 4), (12, 'F#5', 4)],
          [(0, 'G#5', 2), (2, 'C6', 2), (4, 'D#6', 4), (8, 'C6', 2), (10, 'G#5', 2), (12, 'D#5', 4)],
          [(0, 'F6', 2), (2, 'D#6', 1), (3, 'C#6', 2), (6, 'A#5', 2), (8, 'C#6', 2), (10, 'D#6', 2), (12, 'F6', 4)],
          [(0, 'F6', 1), (2, 'F6', 1), (3, 'G#6', 2), (6, 'F6', 2), (8, 'C#6', 4), (12, 'A#5', 4)],
          [(0, 'A#5', 2), (2, 'C#6', 2), (4, 'F#6', 4), (8, 'F6', 2), (10, 'C#6', 2), (12, 'A#5', 4)],
          [(0, 'C6', 4), (4, 'D#6', 4), (8, 'G#6', 8)]]
    MB = [[(0, 'D#6', 4), (4, 'F#6', 4), (8, 'A#6', 8)], [(0, 'C#6', 4), (4, 'F#6', 4), (8, 'A#5', 8)],
          [(0, 'C#6', 4), (4, 'F6', 4), (8, 'A#5', 8)], [(0, 'C6', 4), (4, 'F6', 4), (8, 'A6', 8)]]
    CLAV = [0, 3, 6, 8, 11, 14]
    ARP = ([0, 2, 1, 3], 12, 1)
    b = P(CLEAN, bass='jack', chords=CLAV, chord_vel=0.78, open=True, end_note='A#5', second='echo', echo_oct=1)
    plan = [
        (0, 8, P(b, prog='A', crash=False)),
        (8, 16, P(b, prog='A', arp=([0, 1, 2, 3], 13, 0), dropout=True)),
        (16, 32, P(b, prog='A', mel='A', arp=ARP)),
        (32, 48, P(b, prog='B', mel='B', arp=ARP, second='harm', harm=3)),
        (48, 64, P(b, prog='A', mel='A', arp=ARP)),
        (64, 72, P(b, prog='B', kick=False, snare=False, bass='hold', chords='pad', mel='B', lead_vel=0.72, arp=([0, 1, 2, 3], 12, 1), crash=False)),
        (72, 80, P(b, prog='A', kpat=(0, 8), arp=ARP, dropout=True)),
        (80, 96, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
        (96, 112, P(b, prog='B', mel='B', arp=ARP)),
        (112, 128, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 32, 96, 2)
    return t

def h_mirrorball():
    """Nu-disco house, B minor (C# minor for the last minute), 128 BPM. Bm7 Em7 A D / G A F#m Bm.
    A brass-section lead, lush disco strings, a popping slap bass, PSG flute-like echo."""
    t = song('MIRRORBALL MASSE', SP_128, 128, {BS: 'slap', CH: 'strings', LD: 'brass'})
    A = [Chord('B1', 'D5', 'F#4', 'A4', ['B5', 'D6', 'F#6', 'A6']), Chord('E2', 'D5', 'G4', 'B4', ['E5', 'G5', 'B5', 'D6']),
         Chord('A1', 'C#5', 'E4', 'A4', ['A5', 'C#6', 'E6', 'G6']), Chord('D2', 'A4', 'D5', 'F#4', ['D5', 'F#5', 'A5', 'C#6'])]
    B = [Chord('G1', 'D5', 'G4', 'B4', ['G5', 'B5', 'D6', 'F#6']), Chord('A1', 'C#5', 'E4', 'A4', ['A5', 'C#6', 'E6', 'G6']),
         Chord('F#1', 'C#5', 'F#4', 'A4', ['F#5', 'A5', 'C#6', 'E6']), Chord('B1', 'D5', 'F#4', 'A4', ['B5', 'D6', 'F#6', 'A6'])]
    MA = [[(0, 'F#5', 2), (2, 'B5', 2), (4, 'D6', 2), (6, 'C#6', 2), (8, 'B5', 4), (12, 'A5', 2), (14, 'B5', 2)],
          [(0, 'G5', 2), (2, 'B5', 2), (4, 'E6', 2), (6, 'D6', 2), (8, 'B5', 4), (12, 'G5', 4)],
          [(0, 'A5', 2), (2, 'C#6', 2), (4, 'E6', 2), (6, 'F#6', 2), (8, 'E6', 4), (12, 'C#6', 2), (14, 'E6', 2)],
          [(0, 'F#6', 6), (6, 'E6', 2), (8, 'D6', 8)],
          [(0, 'F#6', 2), (2, 'D6', 2), (4, 'B5', 2), (6, 'D6', 2), (8, 'F#6', 4), (12, 'A6', 4)],
          [(0, 'G6', 4), (4, 'E6', 2), (6, 'B5', 2), (8, 'E6', 4), (12, 'G6', 4)],
          [(0, 'A6', 2), (2, 'G6', 2), (4, 'E6', 2), (6, 'C#6', 2), (8, 'E6', 4), (12, 'A6', 4)],
          [(0, 'F#6', 8), (8, 'D6', 8)]]
    MB = [[(0, 'B5', 4), (4, 'D6', 4), (8, 'G6', 8)], [(0, 'C#6', 4), (4, 'E6', 4), (8, 'A6', 8)],
          [(0, 'A6', 4), (4, 'F#6', 4), (8, 'C#6', 8)], [(0, 'D6', 4), (4, 'F#6', 4), (8, 'B6', 8)]]
    ARP = ([0, 1, 2, 3, 2, 1], 12, 0)
    b = P(CLEAN, bass='funk', chords='pad', chord_vel=0.68, open=True, end_note='B5', second='echo', echo_oct=1)
    plan = [
        (0, 8, P(b, prog='A', crash=False)),
        (8, 16, P(b, prog='A', arp=([0, 1, 2, 1], 13, 0), dropout=True)),
        (16, 32, P(b, prog='A', mel='A', arp=ARP)),
        (32, 48, P(b, prog='B', mel='B', arp=ARP, second='harm', harm=4)),
        (48, 64, P(b, prog='A', mel='A', arp=ARP)),
        (64, 72, P(b, prog='B', kick=False, snare=False, bass='hold', mel='B', lead_vel=0.72, arp=([0, 1, 2, 3], 12, 0), crash=False)),
        (72, 80, P(b, prog='A', kpat=(0, 8), arp=ARP, dropout=True)),
        (80, 96, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
        (96, 112, P(b, prog='B', mel='B', arp=ARP, second='harm', harm=4)),
        (112, 128, P(b, prog='A', mel='A', arp=ARP)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 32, 96, 2)
    return t

def h_lotus_pocket():
    """Oriental deep house, A minor (B minor for the last minute), 112 BPM (28 bars a minute, 4-bar phrases).
    Am F G Em / Dm F Am E. A plucked koto lead, breathy flute chords, a deep syncopated bass."""
    t = song('LOTUS POCKET', SP_112, 112, {BS: 'bass', CH: 'flute', LD: 'koto'})
    A = [Chord('A1', 'E5', 'A4', 'C5', ['A5', 'C6', 'E6', 'C6']), Chord('F1', 'C5', 'F4', 'A4', ['F5', 'A5', 'C6', 'A5']),
         Chord('G1', 'D5', 'G4', 'B4', ['G5', 'B5', 'D6', 'B5']), Chord('E2', 'B4', 'E4', 'G4', ['E5', 'G5', 'B5', 'G5'])]
    B = [Chord('D2', 'A4', 'D5', 'F4', ['D5', 'F5', 'A5', 'F5']), Chord('F1', 'C5', 'F4', 'A4', ['F5', 'A5', 'C6', 'A5']),
         Chord('A1', 'E5', 'A4', 'C5', ['A5', 'C6', 'E6', 'C6']), Chord('E2', 'B4', 'E4', 'G#4', ['E5', 'G#5', 'B5', 'G#5'])]
    MA = [[(0, 'E5', 2), (2, 'A5', 2), (4, 'C6', 2), (6, 'B5', 1), (7, 'A5', 1), (8, 'E5', 4), (12, 'G5', 4)],
          [(0, 'A5', 2), (2, 'C6', 2), (4, 'E6', 4), (8, 'D6', 2), (10, 'C6', 2), (12, 'A5', 4)],
          [(0, 'G5', 2), (2, 'B5', 2), (4, 'D6', 2), (6, 'E6', 2), (8, 'D6', 4), (12, 'B5', 4)],
          [(0, 'E6', 6), (6, 'D6', 2), (8, 'B5', 8)],
          [(0, 'A5', 2), (2, 'C6', 2), (4, 'E6', 2), (6, 'G6', 2), (8, 'E6', 4), (12, 'D6', 4)],
          [(0, 'C6', 4), (4, 'A5', 2), (6, 'C6', 2), (8, 'F6', 4), (12, 'E6', 4)],
          [(0, 'D6', 2), (2, 'E6', 2), (4, 'G6', 4), (8, 'E6', 2), (10, 'D6', 2), (12, 'B5', 4)],
          [(0, 'E6', 8), (8, 'B5', 8)]]
    MB = [[(0, 'F6', 4), (4, 'D6', 4), (8, 'A5', 8)], [(0, 'A6', 4), (4, 'F6', 4), (8, 'C6', 8)],
          [(0, 'E6', 4), (4, 'C6', 4), (8, 'A5', 8)], [(0, 'G#5', 4), (4, 'B5', 4), (8, 'E6', 8)]]
    ARP = ([0, 1, 2, 3], 12, 1)
    b = P(CLEAN, bass='deep', chords='pad', chord_vel=0.7, open=True, phrase=4, end_note='A5', second='echo', echo_oct=1)
    plan = [
        (0, 4, P(b, prog='A', crash=False)),
        (4, 12, P(b, prog='A', arp=([0, 1, 2, 1], 13, 0), dropout=True)),
        (12, 28, P(b, prog='A', mel='A')),
        (28, 36, P(b, prog='B', mel='B', arp=ARP)),
        (36, 48, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
        (48, 56, P(b, prog='B', mel='B', arp=ARP)),
        (56, 64, P(b, prog='A', kick=False, snare=False, bass='hold', mel='A', lead_vel=0.75, arp=([0, 1, 2, 3], 12, 1), crash=False)),
        (64, 68, P(b, prog='A', kpat=(0, 8), arp=ARP, dropout=True)),
        (68, 84, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
        (84, 92, P(b, prog='B', mel='B', arp=ARP)),
        (92, 112, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 28, 84, 2)
    return t

def h_hyperspace_hustle():
    """Electro-funk house, C minor (D minor for the last minute), 128 BPM. Cm Ab Bb G / Fm Ab Bb G.
    A talking "vocal" formant lead, synth-brass stabs, a bouncing electro bass."""
    t = song('HYPERSPACE HUSTLE', SP_128, 128, {BS: 'bass', CH: [(0, 'brass'), (64, 'dpad'), (72, 'brass')], LD: 'vox'})
    A = [Chord('C2', 'G4', 'C5', 'D#5', ['C5', 'D#5', 'G5', 'C6']), Chord('G#1', 'G#4', 'C5', 'D#5', ['G#4', 'C5', 'D#5', 'G#5']),
         Chord('A#1', 'A#4', 'D5', 'F4', ['A#4', 'D5', 'F5', 'A#5']), Chord('G1', 'B4', 'D5', 'G4', ['G4', 'B4', 'D5', 'G5'])]
    B = [Chord('F1', 'G#4', 'C5', 'F4', ['F5', 'G#5', 'C6', 'F6']), Chord('G#1', 'G#4', 'C5', 'D#5', ['G#4', 'C5', 'D#5', 'G#5']),
         Chord('A#1', 'A#4', 'D5', 'F4', ['A#4', 'D5', 'F5', 'A#5']), Chord('G1', 'B4', 'D5', 'G4', ['G4', 'B4', 'D5', 'G5'])]
    MA = [[(0, 'G5', 2), (2, 'C6', 1), (3, 'D#6', 3), (6, 'D6', 2), (8, 'C6', 2), (10, 'G5', 2), (12, 'A#5', 2), (14, 'C6', 2)],
          [(0, 'G#5', 2), (2, 'C6', 1), (3, 'D#6', 3), (6, 'F6', 2), (8, 'D#6', 4), (12, 'C6', 4)],
          [(0, 'A#5', 2), (2, 'D6', 1), (3, 'F6', 3), (6, 'G6', 2), (8, 'F6', 2), (10, 'D6', 2), (12, 'A#5', 4)],
          [(0, 'B5', 4), (4, 'D6', 4), (8, 'G6', 8)],
          [(0, 'C6', 2), (2, 'D#6', 1), (3, 'G6', 3), (6, 'F6', 2), (8, 'D#6', 2), (10, 'D6', 2), (12, 'C6', 4)],
          [(0, 'C6', 2), (2, 'D#6', 1), (3, 'G#6', 3), (6, 'G6', 2), (8, 'F6', 4), (12, 'D#6', 4)],
          [(0, 'D6', 2), (2, 'F6', 1), (3, 'A#6', 3), (6, 'G#6', 2), (8, 'G6', 4), (12, 'F6', 4)],
          [(0, 'G6', 8), (8, 'B5', 4), (12, 'D6', 4)]]
    MB = [[(0, 'G#5', 4), (4, 'C6', 4), (8, 'F6', 8)], [(0, 'C6', 4), (4, 'D#6', 4), (8, 'G#6', 8)],
          [(0, 'D6', 4), (4, 'F6', 4), (8, 'A#6', 8)], [(0, 'B5', 4), (4, 'D6', 4), (8, 'G6', 8)]]
    STAB = [0, 3, 8, 11, 14]
    ARP = ([0, 1, 2, 3, 2, 1], 12, 1)
    b = P(CLEAN, bass='electro', chords=STAB, chord_vel=0.75, open=True, end_note='C6', second='echo', echo_oct=1)
    plan = [
        (0, 8, P(b, prog='A', crash=False)),
        (8, 16, P(b, prog='A', arp=([0, 1, 2, 3], 13, 0), dropout=True)),
        (16, 32, P(b, prog='A', mel='A', arp=ARP)),
        (32, 48, P(b, prog='B', mel='B', arp=ARP, second='harm', harm=3)),
        (48, 64, P(b, prog='A', mel='A', arp=ARP)),
        (64, 72, P(b, prog='B', kick=False, snare=False, bass='hold', chords='pad', mel='B', lead_vel=0.72, arp=([0, 1, 2, 3], 12, 1), crash=False)),
        (72, 80, P(b, prog='A', kpat=(0, 8), arp=ARP, dropout=True)),
        (80, 96, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
        (96, 112, P(b, prog='B', mel='B', arp=ARP)),
        (112, 128, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 32, 96, 2)
    return t

def h_glass_table():
    """Progressive house, Eb major (F major for the last minute), 128 BPM. Eb Bb Cm Ab / Fm Ab Eb Bb.
    A celesta / music-box lead, big disco strings, a galloping bass, sparkling PSG arpeggios."""
    t = song('GLASS TABLE', SP_128, 128, {BS: 'bass', CH: 'strings', LD: 'celesta'})
    A = [Chord('D#2', 'A#4', 'D#5', 'G4', ['D#5', 'G5', 'A#5', 'D6']), Chord('A#1', 'F4', 'A#4', 'D5', ['A#4', 'D5', 'F5', 'A5']),
         Chord('C2', 'G4', 'C5', 'D#5', ['C5', 'D#5', 'G5', 'A#5']), Chord('G#1', 'G#4', 'C5', 'D#5', ['G#4', 'C5', 'D#5', 'G5'])]
    B = [Chord('F1', 'G#4', 'C5', 'F4', ['F5', 'G#5', 'C6', 'D#6']), Chord('G#1', 'G#4', 'C5', 'D#5', ['G#4', 'C5', 'D#5', 'G5']),
         Chord('D#2', 'A#4', 'D#5', 'G4', ['D#5', 'G5', 'A#5', 'D6']), Chord('A#1', 'F4', 'A#4', 'D5', ['A#4', 'D5', 'F5', 'A5'])]
    MA = [[(0, 'G5', 2), (2, 'A#5', 2), (4, 'D#6', 2), (6, 'F6', 2), (8, 'G6', 4), (12, 'F6', 2), (14, 'D#6', 2)],
          [(0, 'F6', 2), (2, 'D6', 2), (4, 'A#5', 2), (6, 'D6', 2), (8, 'F6', 4), (12, 'A#5', 4)],
          [(0, 'G5', 2), (2, 'C6', 2), (4, 'D#6', 2), (6, 'G6', 2), (8, 'F6', 4), (12, 'D#6', 2), (14, 'D6', 2)],
          [(0, 'C6', 6), (6, 'D#6', 2), (8, 'G#6', 8)],
          [(0, 'G6', 2), (2, 'F6', 2), (4, 'D#6', 2), (6, 'G6', 2), (8, 'A#6', 4), (12, 'G6', 4)],
          [(0, 'F6', 2), (2, 'A#6', 2), (4, 'F6', 2), (6, 'D6', 2), (8, 'F6', 4), (12, 'D6', 4)],
          [(0, 'D#6', 2), (2, 'G6', 2), (4, 'C7', 4), (8, 'A#6', 2), (10, 'G6', 2), (12, 'D#6', 4)],
          [(0, 'G#6', 8), (8, 'G6', 8)]]
    MB = [[(0, 'C6', 4), (4, 'F6', 4), (8, 'G#6', 8)], [(0, 'D#6', 4), (4, 'G#6', 4), (8, 'C7', 8)],
          [(0, 'G6', 4), (4, 'A#6', 4), (8, 'D#6', 8)], [(0, 'F6', 4), (4, 'D6', 4), (8, 'A#5', 8)]]
    ARP = ([0, 1, 2, 3, 2, 1], 11, 1)
    b = P(CLEAN, bass='gallop', chords='pad', chord_vel=0.66, open=True, end_note='G6', second='echo', echo_oct=1)
    plan = [
        (0, 8, P(b, prog='A', bass='pulse', crash=False, arp=([0, 1, 2, 3], 12, 0))),
        (8, 16, P(b, prog='A', arp=ARP, dropout=True)),
        (16, 32, P(b, prog='A', mel='A', arp=ARP)),
        (32, 48, P(b, prog='B', mel='B', arp=ARP, second='harm', harm=4)),
        (48, 64, P(b, prog='A', mel='A', arp=ARP)),
        (64, 72, P(b, prog='B', kick=False, snare=False, bass='hold', mel='B', lead_vel=0.75, arp=([0, 1, 2, 3], 11, 1), crash=False)),
        (72, 80, P(b, prog='A', kpat=(0, 8), arp=ARP, dropout=True)),
        (80, 96, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
        (96, 112, P(b, prog='B', mel='B', arp=ARP)),
        (112, 128, P(b, prog='A', mel='A', arp=ARP, second='harm', harm=3)),
    ]
    render(t, plan, {'A': A, 'B': B}, {'A': MA, 'B': MB}, 32, 96, 2)
    return t

# ----------------------------------------------------------------------------- trance
GM.PATCH.update({
    # supersaw-ish: one fed-back modulator into three detuned carriers, so it beats like a stack of saws
    'ssaw':   dict(alg=5, fb=6, ams=0, fms=2, ops=[(0, 1, 18, 1, 31, 0, 3, 1, 2, 7), (3, 1, 10, 1, 30, 0, 2, 1, 2, 7),
                                                   (7, 1, 10, 1, 30, 0, 2, 1, 2, 7), (0, 2, 20, 1, 30, 0, 3, 1, 2, 7)]),
    # hoover: an octave-down growl with vibrato
    'hoover': dict(alg=4, fb=7, ams=0, fms=3, ops=[(0, 0, 22, 1, 26, 0, 3, 1, 2, 7), (3, 1, 8, 1, 24, 0, 2, 1, 2, 7),
                                                   (7, 1, 30, 1, 26, 0, 3, 1, 2, 7), (7, 1, 12, 1, 24, 0, 2, 1, 2, 7)]),
    # short bright trance pluck
    'tpluck': dict(alg=4, fb=4, ams=0, fms=0, ops=[(0, 2, 26, 1, 31, 0, 14, 8, 10, 8), (0, 1, 4, 1, 31, 0, 12, 7, 9, 8),
                                                   (3, 1, 30, 1, 31, 0, 14, 8, 10, 8), (7, 1, 8, 1, 31, 0, 12, 7, 9, 8)]),
    # big warm pad: four slow detuned carriers
    'trpad':  dict(alg=7, fb=3, ams=0, fms=2, ops=[(0, 1, 28, 0, 14, 0, 2, 1, 2, 6), (3, 1, 28, 0, 14, 0, 2, 1, 2, 6),
                                                   (7, 2, 34, 0, 14, 0, 2, 1, 2, 6), (0, 1, 30, 0, 14, 0, 2, 1, 2, 6)]),
})

_NN = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B']
def _nm(m): return _NN[m % 12] + str(m // 12 - 1)
def _in(pc, lo): return lo + (pc - lo) % 12               # pitch class pc, in the octave from midi note lo

def mk(sym):
    """a Chord from a name like 'Am', 'F', 'C#m', 'Bb': bass root, fifth on FM, root and third on PSG, arp tones"""
    r = sym[:2] if len(sym) > 1 and sym[1] in '#b' else sym[:1]
    pc = NOTE[r] % 12; third = 3 if sym.endswith('m') else 4
    root = _in(pc, n('F1')); fifth = _in(pc + 7, n('F4'))
    p1, p2 = _in(pc, n('E4')), _in(pc + third, n('E4'))
    a = _in(pc, n('C5'))
    return Chord(_nm(root), _nm(fifth), _nm(p1), _nm(p2), [_nm(a), _nm(a + third), _nm(a + 7), _nm(a + 12)])

def M(text):
    """melody bars from 'E5.2 A5.2 r.2 ... | ...' (note.steps, r = rest); every bar is 16 steps"""
    bars = []
    for b in text.split('|'):
        st, bar = 0, []
        for tok in b.split():
            nm, ln = tok.split('.'); ln = int(ln)
            if nm != 'r': bar.append((st, nm, ln))
            st += ln
        assert st == 16, (b, st)
        bars.append(bar)
    return bars

GATE = [0, 2, 3, 6, 8, 10, 11, 14]                 # the trance gate: chords chopped in a pumping 16th pattern

def trance(title, bpm, A, B, MA, MB, lead, ch, bass_patch, bass, chmode, arp, ton, dom, harm=3,
           bd_lead='piano', bd_ch=None, chord_vel=0.7, gate_len=2, lead_vel=0.8, intro_arp=([0, 1, 2, 1], 13, 0)):
    """Twelve trance songs share one shape: intro, build (drums drop out with a riser), theme, theme B to the
    first minute, theme with harmony, a breakdown with the drums out, a build to a held chord on the second
    minute, the big drop, and the last minute up a tone. 144 BPM songs are 144 bars (36 a minute), 128 BPM 128."""
    fast = bpm == 144
    bars, bpmin = (144, 36) if fast else (128, 32)
    bd0, bd1 = (52, 64) if fast else (48, 56)
    t = song(title, SP_144 if fast else SP_128, bars,
             {BS: bass_patch, CH: [(0, ch)] + ([(bd0, bd_ch), (bd1, ch)] if bd_ch else []),
              LD: [(0, lead), (bd0, bd_lead), (bd1, lead)]})
    progs = {'A': [mk(x) for x in A.split()], 'B': [mk(x) for x in B.split()]}
    mels = {'A': M(MA) if isinstance(MA, str) else MA, 'B': M(MB) if isinstance(MB, str) else MB}
    b = P(CLEAN, bass=bass, chords=chmode, chord_vel=chord_vel, gate_len=gate_len, open=True, phrase=4,
          second='echo', echo_oct=1, lead_vel=lead_vel)
    H = {}                                         # the themes are chords now, so no separate harmony line
    drop = lambda **k: P(b, arp=arp, stack=True, chords=None, psg_chords=False, second=None, **k)
    bd = P(b, prog='A', mel='A', kick=False, snare=False, bass='hold', chords='pad', lead_vel=lead_vel * 0.9,
           arp=(arp[0], arp[1] + 1, arp[2]), crash=False)
    intro, build = P(b, prog='A', crash=False, chords=None), P(b, prog='A', arp=intro_arp, dropout=True, riser=True)
    if fast:
        plan = [(0, 8, intro), (8, 16, build),
                (16, 32, drop(prog='A', mel='A')), (32, 36, drop(prog='B', mel='B', end_note=ton)),
                (36, 52, drop(prog='A', mel='A', **H)), (52, 64, bd), (64, 72, P(b, prog='A', arp=arp, end_note=dom)),
                (72, 88, drop(prog='A', mel='A', **H)), (88, 96, drop(prog='B', mel='B', **H)),
                (96, 104, drop(prog='A', mel='A')), (104, 108, drop(prog='B', mel='B', end_note=ton)),
                (108, 124, drop(prog='A', mel='A', **H)), (124, 132, drop(prog='B', mel='B')),
                (132, 140, drop(prog='A', mel='A', **H)), (140, 144, drop(prog='B', mel='B', end_note=ton, **H))]
        shift_bar = 108
    else:
        plan = [(0, 8, intro), (8, 16, build),
                (16, 24, drop(prog='A', mel='A')), (24, 32, drop(prog='B', mel='B', end_note=ton)),
                (32, 48, drop(prog='A', mel='A', **H)), (48, 56, bd), (56, 64, P(b, prog='A', arp=arp, end_note=dom)),
                (64, 80, drop(prog='A', mel='A', **H)), (80, 88, drop(prog='B', mel='B')),
                (88, 96, drop(prog='B', mel='B', end_note=ton, **H)),
                (96, 112, drop(prog='A', mel='A', **H)), (112, 116, drop(prog='B', mel='B')),
                (116, 124, drop(prog='A', mel='A', **H)), (124, 128, drop(prog='B', mel='B', end_note=ton, **H))]
        shift_bar = 96
    for b0, b1, f in plan:                         # the chord channel plays the lead's sound under the themes
        t.instrument(CH, b0 * 16, lead if f.get('stack') else bd_ch if (f is bd and bd_ch) else ch)
    render(t, plan, progs, mels, bpmin, shift_bar, 2)
    return t

def t_velvet_horizon():
    return trance('VELVET HORIZON', 144, 'Am F C G', 'F G Em Am',
        'E5.2 A5.2 C6.2 E6.2 D6.2 C6.2 B5.2 C6.2 | A5.4 C6.2 F6.4 E6.2 C6.4 | G5.2 C6.2 E6.2 G6.2 F6.2 E6.2 D6.2 E6.2 | D6.6 B5.2 G5.8 |'
        'E6.2 A6.2 G6.2 E6.2 C6.2 E6.2 A6.4 | A6.4 G6.2 F6.2 C6.4 F6.4 | E6.2 G6.2 C7.4 B6.2 G6.2 E6.4 | D6.4 G6.4 B6.8',
        'A6.4 F6.4 C6.8 | B6.4 G6.4 D6.8 | G6.4 E6.4 B5.8 | C6.4 E6.4 A6.8',
        'ssaw', 'trpad', 'bass', 'roll', 'pad', ([0, 1, 2, 3, 2, 1], 12, 1), 'A5', 'B5', bd_lead='piano', chord_vel=0.62)

def t_cue_ball_sunrise():
    return trance('CUE BALL SUNRISE', 128, 'D A Bm G', 'Em G A D',
        'F#5.2 A5.2 D6.2 F#6.2 E6.4 D6.4 | C#6.2 E6.2 A6.4 G6.2 F#6.2 E6.4 | D6.2 F#6.2 B6.4 A6.2 F#6.2 D6.4 | B5.4 D6.4 G6.8 |'
        'A6.2 F#6.2 D6.2 F#6.2 A6.4 D7.4 | C#7.4 A6.2 E6.2 C#6.4 E6.4 | D6.2 F#6.2 A6.2 B6.2 A6.2 F#6.2 D6.4 | B5.2 D6.2 G6.4 F#6.4 E6.4',
        'G6.4 E6.4 B5.8 | B6.4 G6.4 D6.8 | A6.4 E6.4 C#6.8 | D6.4 F#6.4 A6.8',
        'pluck', 'strings', 'sub', 'pulse', 'pad', ([0, 1, 2, 3], 12, 1), 'D6', 'B5', harm=0, bd_lead='vibe', chord_vel=0.6)

def t_eight_ball_aurora():
    return trance('EIGHT BALL AURORA', 144, 'Em C G D', 'C D Bm Em',
        'B5.2 E6.2 G6.2 B6.2 A6.2 G6.2 F#6.2 G6.2 | E6.4 G6.2 C7.4 B6.2 G6.4 | D6.2 G6.2 B6.2 D7.2 C7.2 B6.2 A6.2 B6.2 | A6.6 F#6.2 D6.8 |'
        'G6.2 B6.2 E7.4 D7.2 B6.2 G6.4 | G6.4 E6.2 G6.2 C7.8 | B6.2 A6.2 G6.2 D6.2 G6.4 B6.4 | A6.4 F#6.4 D6.4 F#6.4',
        'E6.4 G6.4 C7.8 | F#6.4 A6.4 D7.8 | D7.4 B6.4 F#6.8 | E6.4 G6.4 B6.8',
        'gbell', 'saw', 'bass', 'roll', GATE, ([0, 2, 1, 3], 12, 1), 'E6', 'A5', bd_ch='choir', bd_lead='gbell', gate_len=1, chord_vel=0.66)

def t_spin_cycle():
    return trance('SPIN CYCLE', 144, 'F#m F#m D E', 'Bm D E F#m',
        'F#5.1 F#5.1 C#6.2 F#5.1 F#5.1 A5.2 F#5.1 F#5.1 E6.2 C#6.4 | F#5.1 F#5.1 C#6.2 F#5.1 F#5.1 A5.2 B5.2 C#6.2 E6.4 |'
        'D6.2 A5.2 F#5.2 A5.2 D6.2 E6.2 F#6.4 | E6.2 B5.2 G#5.2 B5.2 E6.4 G#6.4 |'
        'A6.2 F#6.2 C#6.2 F#6.2 A6.2 G#6.2 F#6.4 | C#7.4 A6.2 F#6.2 E6.4 C#6.4 | D6.2 F#6.2 A6.2 D7.2 C#7.2 A6.2 F#6.4 | G#6.4 E6.4 B5.4 G#5.4',
        'B5.4 D6.4 F#6.8 | A5.4 D6.4 F#6.8 | B5.4 E6.4 G#6.8 | A5.4 C#6.4 F#6.8',
        'acid', 'dpad', 'bass', 'roll', 'pad', ([0, 1, 2, 1], 12, 0), 'C#6', 'G#5', bd_lead='flute', chord_vel=0.55)

def t_chalk_and_starlight():
    return trance('CHALK AND STARS', 128, 'C#m A E B', 'A B G#m C#m',
        'G#5.4 C#6.4 E6.6 D#6.2 | C#6.4 B5.4 A5.8 | B5.4 E6.4 G#6.6 F#6.2 | F#6.8 D#6.8 |'
        'E6.4 G#6.4 C#7.6 B6.2 | A6.4 G#6.2 E6.2 C#6.8 | B5.2 E6.2 G#6.4 B6.4 G#6.4 | F#6.4 D#6.4 B5.8',
        'C#6.4 E6.4 A6.8 | D#6.4 F#6.4 B6.8 | B6.4 G#6.4 D#6.8 | C#6.4 E6.4 G#6.8',
        'vox', 'choir', 'bass', 'gallop', 'pad', ([0, 1, 2, 3, 2, 1], 12, 1), 'C#6', 'D#6', bd_lead='piano', chord_vel=0.6)

def t_long_pot_lullaby():
    return trance('LONG POT LULLABY', 128, 'Fm Db Ab Eb', 'Bbm Db Eb Fm',
        'C5.2 F5.2 Ab5.2 F5.2 C5.2 F5.2 Ab5.2 C6.2 | Db6.4 C6.2 Ab5.2 F5.4 Ab5.4 | Eb5.2 Ab5.2 C6.2 Ab5.2 Eb5.2 Ab5.2 C6.2 Eb6.2 | Db6.4 C6.2 Bb5.2 G5.8 |'
        'Ab5.2 C6.2 F6.4 Eb6.2 C6.2 Ab5.4 | F5.4 Ab5.2 Db6.2 C6.4 Ab5.4 | C6.2 Bb5.2 Ab5.2 Eb5.2 Ab5.4 C6.4 | Bb5.4 G5.4 Eb5.8',
        'Db6.4 Bb5.4 F5.8 | F5.4 Ab5.4 Db6.8 | G5.4 Bb5.4 Eb6.8 | F5.4 Ab5.4 C6.8',
        'piano', 'trpad', 'bass', 'pulse', 'pad', ([0, 1, 2, 3], 12, 1), 'C6', 'G5', harm=0, bd_lead='strings', chord_vel=0.6, lead_vel=0.9)

def t_baize_runner():
    return trance('BAIZE RUNNER', 144, 'Dm Bb Gm A', 'Bb C A Dm',
        'D5.2 r.1 D5.1 F5.2 A5.2 G5.2 F5.2 E5.2 F5.2 | D5.2 r.1 D5.1 F5.2 Bb5.4 A5.2 F5.4 | G5.2 r.1 G5.1 Bb5.2 D6.4 C6.2 Bb5.4 | A5.4 C#6.4 E6.4 C#6.4 |'
        'D6.2 r.1 D6.1 C6.2 A5.2 F5.2 A5.2 C6.2 D6.2 | F6.4 D6.2 Bb5.2 F5.4 D6.4 | Bb5.2 D6.2 G6.4 F6.2 D6.2 Bb5.4 | A5.4 E6.4 C#6.8',
        'D6.4 F6.4 Bb5.8 | E6.4 G6.4 C6.8 | C#6.4 E6.4 A5.8 | D6.4 F6.4 A6.8',
        'hoover', 'organ', 'reese', 'roll', [0, 3, 6, 8, 11, 14], ([0, 2, 1, 3], 12, 1), 'D6', 'C#6',
        bd_ch='choir', bd_lead='sqlead', chord_vel=0.62)

def t_golden_break():
    return trance('GOLDEN BREAK', 144, 'Bm G D A', 'G A F#m Bm',
        'F#5.2 B5.2 D6.2 F#6.4 E6.2 D6.2 C#6.2 | D6.4 B5.2 G5.2 B5.4 D6.4 | A5.2 D6.2 F#6.2 A6.4 G6.2 F#6.2 E6.2 | E6.6 C#6.2 A5.8 |'
        'B6.4 A6.2 F#6.2 D6.4 F#6.4 | G6.4 F#6.2 D6.2 B5.4 D6.4 | F#6.2 A6.2 D7.4 C#7.2 A6.2 F#6.4 | E6.4 C#6.4 A5.4 C#6.4',
        'B5.4 D6.4 G6.8 | C#6.4 E6.4 A6.8 | A6.4 F#6.4 C#6.8 | B5.4 D6.4 F#6.8',
        'saw', 'tpluck', 'bass', 'roll', GATE, ([0, 1, 2, 3, 2, 1], 12, 1), 'B5', 'C#6', bd_ch='strings', bd_lead='gbell', gate_len=1, chord_vel=0.7)

def t_side_pocket_skies():
    return trance('SIDE POCKET SKIES', 144, 'Gm Eb Bb F', 'Cm Eb F Gm',
        'D6.2 G6.2 F6.2 D6.2 Bb5.2 C6.2 D6.4 | Eb6.4 D6.2 C6.2 Bb5.4 G5.4 | F5.2 Bb5.2 D6.2 F6.2 Eb6.2 D6.2 C6.4 | C6.6 A5.2 F5.8 |'
        'G6.2 A6.2 Bb6.4 A6.2 G6.2 D6.4 | Eb6.2 G6.2 Bb6.4 G6.4 Eb6.4 | D6.2 F6.2 Bb6.4 A6.2 F6.2 D6.4 | C6.4 F6.4 A6.8',
        'C6.4 Eb6.4 G6.8 | Bb5.4 Eb6.4 G6.8 | A5.4 C6.4 F6.8 | Bb5.4 D6.4 G6.8',
        'flute', 'strings', 'bass', 'roll', 'pad', ([0, 1, 2, 3], 12, 1), 'D6', 'A5', bd_lead='koto', chord_vel=0.6)

def t_mirror_shot():
    return trance('MIRROR SHOT', 144, 'Cm Ab Eb Bb', 'Fm Ab Bb Cm',
        'C6.2 Eb6.2 G6.2 C6.2 Eb6.2 G6.2 C7.4 | C7.2 Bb6.2 Ab6.2 Eb6.2 C6.4 Eb6.4 | Bb5.2 Eb6.2 G6.2 Bb5.2 Eb6.2 G6.2 Bb6.4 | Ab6.4 F6.4 D6.8 |'
        'G6.2 C7.2 Eb7.4 D7.2 C7.2 G6.4 | C7.4 Ab6.2 Eb6.2 C6.4 Eb6.4 | G6.2 Bb6.2 Eb7.4 D7.2 Bb6.2 G6.4 | F6.4 D6.4 Bb5.4 D6.4',
        'C6.4 F6.4 Ab6.8 | Eb6.4 Ab6.4 C7.8 | D6.4 F6.4 Bb6.8 | Eb6.4 G6.4 C7.8',
        'sqlead', 'brass', 'reese', 'roll', GATE, ([0, 2, 1, 3, 2, 1], 12, 1), 'C6', 'D6', bd_ch='dpad', bd_lead='wlead', gate_len=1, chord_vel=0.62)

def t_prism_shot():
    return trance('PRISM SHOT', 144, 'E B C#m A', 'C#m A B E',
        'G#5.2 B5.2 E6.2 G#6.2 F#6.2 E6.2 D#6.2 E6.2 | F#6.4 D#6.2 B5.2 D#6.4 F#6.4 | E6.2 G#6.2 C#7.4 B6.2 G#6.2 E6.4 | C#6.6 E6.2 A6.8 |'
        'B6.2 G#6.2 E6.2 G#6.2 B6.4 E7.4 | D#7.4 B6.2 F#6.2 D#6.4 F#6.4 | E6.2 G#6.2 B6.2 C#7.2 B6.2 G#6.2 E6.4 | C#6.4 E6.4 A6.4 F#6.4',
        'C#6.4 E6.4 G#6.8 | C#6.4 E6.4 A6.8 | D#6.4 F#6.4 B6.8 | E6.4 G#6.4 B6.8',
        'tpluck', 'trpad', 'bass', 'roll', 'pad', ([0, 1, 2, 3, 2, 1], 11, 1), 'E6', 'C#6', harm=0, bd_lead='celesta', chord_vel=0.6, lead_vel=0.9)

def t_final_frame():
    return trance('FINAL FRAME', 144, 'Bb F Gm Eb', 'Cm Eb F Bb',
        'D6.2 F6.2 Bb6.4 A6.2 F6.2 D6.4 | C6.4 F6.2 A6.2 C7.4 A6.4 | Bb6.2 A6.2 G6.2 D6.2 G6.4 Bb6.4 | G6.6 F6.2 Eb6.8 |'
        'F6.2 Bb6.2 D7.4 C7.2 Bb6.2 F6.4 | A6.4 C7.2 A6.2 F6.4 C6.4 | D6.2 G6.2 Bb6.2 D7.2 C7.2 Bb6.2 G6.4 | Bb6.4 G6.4 Eb6.4 G6.4',
        'C6.4 Eb6.4 G6.8 | Bb5.4 Eb6.4 G6.8 | A5.4 C6.4 F6.8 | Bb5.4 D6.4 F6.8',
        'brass', 'choir', 'bass', 'gallop', 'pad', ([0, 1, 2, 3], 12, 1), 'D6', 'G5', harm=0, bd_lead='strings', chord_vel=0.6)

# ---- Baize Runner-style riff songs: random key, random lead sound, riffs written by rule
import random
ROMAN = {'i': (0, 'm'), 'iv': (5, 'm'), 'v': (7, 'm'), 'V': (7, ''), 'VI': (8, ''), 'VII': (10, ''), 'III': (3, '')}
PROG_A = ['i VI iv V', 'i VII VI V', 'i iv VI V', 'i VI III VII', 'i VI VII V', 'i iv VII V']
PROG_B = ['VI VII V i', 'iv VI V i', 'VI iv V i', 'VII VI V i']
# rhythms taken from Baize Runner: (step, length); 's' bars start with the stutter (a note, a rest, the same note)
RIFF = {'s1': [(0, 2), (3, 1), (4, 2), (6, 2), (8, 2), (10, 2), (12, 2), (14, 2)],
        's2': [(0, 2), (3, 1), (4, 2), (6, 4), (10, 2), (12, 4)],
        'q':  [(0, 4), (4, 4), (8, 4), (12, 4)],
        'm':  [(0, 2), (2, 2), (4, 4), (8, 2), (10, 2), (12, 4)],
        'end': [(0, 4), (4, 4), (8, 8)]}
SHAPE_A = ['s1', 's2', 's2', 'q', 's1', 'm', 'm', 'end']

def riff_song(title, seed, key, lead, stab, bassp, bd_lead):
    rng = random.Random(seed)
    A, B = rng.choice(PROG_A).split(), rng.choice(PROG_B).split()
    def pcs(r): o, q = ROMAN[r]; return {(key + o) % 12, (key + o + (3 if q == 'm' else 4)) % 12, (key + o + 7) % 12}
    def scale(r): sc = {(key + d) % 12 for d in (0, 2, 3, 5, 7, 8, 10)}; return (sc - {(key + 10) % 12}) | {(key + 11) % 12} if r == 'V' else sc
    sym = lambda r: _NN[(key + ROMAN[r][0]) % 12] + ROMAN[r][1]
    lo = _in(key, rng.choice([62, 65, 67]))               # the riff's home key note, around Baize Runner's register
    def chord_tone(target, r, lo_, hi_):
        c = [m for m in range(lo_, hi_ + 1) if m % 12 in pcs(r)]
        return min(c, key=lambda m: (abs(m - target), rng.random()))
    def step(cur, r, d, lo_, hi_):
        sc = scale(r); m = cur + d
        while m % 12 not in sc: m += d
        return m if lo_ <= m <= hi_ else step(cur, r, -d, lo_, hi_)
    def bar(kind, r, cur, lo_, hi_, first=False):
        hi_ = min(hi_, n('B6')); lo_ = min(lo_, hi_ - 12)   # never shrill: Baize Runner tops out at B6
        out = []
        for i, (st, ln) in enumerate(RIFF[kind]):
            if i == 0: m = chord_tone(cur + rng.choice([-3, -2, 0, 2, 3, 4]), r, lo_, hi_)
            elif i == 1 and kind[0] == 's': m = out[0][1]
            elif kind == 'end' and i == 2: m = chord_tone(cur - 2, r, lo_, hi_)
            elif st % 4 == 0: m = chord_tone(cur + rng.choice([-4, -3, 3, 4, 5]), r, lo_, hi_)
            else: m = step(cur, r, rng.choice([-1, 1, 1]), lo_, hi_)
            out.append((st, m, ln)); cur = m
        return [(st, _nm(m), ln) for st, m, ln in out], cur
    MA, cur = [], lo + 7
    for k, kind in enumerate(SHAPE_A):
        lift = 5 if k >= 4 else 0                         # the second half of the theme sits higher
        b_, cur = bar(kind, A[k % 4], cur + (lift if k == 4 else 0), lo - 2 + lift, lo + 14 + lift)
        MA.append(b_)
    MB, cur = [], lo + 10
    for k in range(4):
        b_, cur = bar('end', B[k], cur + 2, lo + 2, lo + 19); MB.append(b_)
    last = ROMAN[A[3]]
    ton = _nm(_in(key, lo + 5))
    dom = _nm(_in(key + last[0] + (3 if last[1] == 'm' else 4), lo + 5))
    t = trance(title, 144, ' '.join(sym(r) for r in A), ' '.join(sym(r) for r in B), MA, MB,
               lead, stab, bassp, 'roll', [0, 3, 6, 8, 11, 14], (rng.choice([[0, 2, 1, 3], [0, 1, 2, 3, 2, 1], [0, 1, 2, 1]]), 12, 1),
               ton, dom, bd_ch='choir', bd_lead=bd_lead, chord_vel=0.62)
    t.info = dict(key=_NN[key] + ' minor', prog=' '.join(sym(r) for r in A), lead=lead, stab=stab, bass=bassp, bd=bd_lead)
    return t

NAMES = ['VELVET HORIZON', 'CUE BALL SUNRISE', 'EIGHT BALL AURORA', 'SPIN CYCLE', 'CHALK AND STARS', 'LONG POT LULLABY',
         None, 'GOLDEN BREAK', 'SIDE POCKET SKIES', 'MIRROR SHOT', 'PRISM SHOT', 'FINAL FRAME']
def _riff_cast():
    rng = random.Random(1987)
    keys = [k for k in range(12) if k != 2]; rng.shuffle(keys)          # every key but D (Baize Runner's)
    leads = ['ssaw', 'saw', 'sqlead', 'wlead', 'brass', 'acid', 'vox', 'gbell', 'tpluck', 'pumpsyn', 'piano']; rng.shuffle(leads)
    stabs = ['organ', 'brass', 'clav', 'tpluck', 'marimba', 'saw'] * 2; rng.shuffle(stabs)
    bds = ['sqlead', 'strings', 'flute', 'koto', 'gbell', 'vibe', 'celesta', 'steel', 'wlead', 'marimba', 'choir']; rng.shuffle(bds)
    cast, i = [], 0
    for slot, nm in enumerate(NAMES):
        if nm is None: cast.append(None); continue
        stab = next(x for x in stabs if x != leads[i]); stabs.remove(stab)
        bd = next(x for x in bds if x != leads[i]); bds.remove(bd)
        cast.append((nm, 100 + slot, keys[i], leads[i], stab, rng.choice(['reese', 'bass']), bd)); i += 1
    return cast
RIFF_CAST = _riff_cast()
def _riff(slot): return lambda: riff_song(*RIFF_CAST[slot])

GENRES = {
    'house': [('house_1', h_zero_g_break), ('house_2', h_black_hole_pocket), ('house_3', h_orbit_shot),
              ('house_4', h_nebula_cushion), ('house_5', h_comet_spin), ('house_6', h_starlight_rack),
              ('house_7', h_island_break), ('house_8', h_jack_the_rack), ('house_9', h_mirrorball),
              ('house_10', h_lotus_pocket), ('house_11', h_hyperspace_hustle), ('house_12', h_glass_table)],
    'trance': [('trance_%d' % (k + 1), t_baize_runner if k == 6 else _riff(k)) for k in range(12)],
}

def main():
    os.makedirs(OUT, exist_ok=True)
    only = sys.argv[1:]
    for genre, songs in GENRES.items():
        if only and genre not in only: continue
        for fname, fn in songs:
            t = fn()
            size = t.write(os.path.join(OUT, fname + '.vgm'))
            sec = t.frames / 60
            marks = [round(t.frame(m * 16 * (t.bars // 4)) / 60, 3) for m in range(1, 4)]
            print('%-8s %-18s %3d bars  %d:%02d  minute marks %s s  VGM %6d bytes' %
                  (fname, t.title, t.bars, sec // 60, sec % 60, marks, size))

if __name__ == '__main__':
    main()
