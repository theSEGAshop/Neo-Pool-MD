#!/usr/bin/env python3
"""Neo-Pool music: three original tracks written straight to VGM (YM2612 + SN76489 + PCM drum stream)
for SGDK's XGM2 driver (rescomp converts the VGM). All melodies, chords, patches and drum sounds are
composed/synthesised here; nothing is sampled or transcribed.

  house   "Corner Pocket"       deep house, 120 BPM, 48 bars (1:36)
  trance  "Green Baize Dreams"  relaxing trance, 128.6 BPM, 56 bars (1:45)
  pop     "Rack 'Em Up"         synth pop, 112.5 BPM, 44 bars (1:34)

Voices: FM 1-5 (FM 6 is the XGM2 PCM DAC), PSG tones 0-2; drums are one pre-mixed PCM sample per beat
(kick/clap/snare/hats rendered with their tails) on a single VGM stream, so the music uses one of the
driver's three PCM channels and the sound effects keep the other two. Tempos are whole 60 Hz frames
per 16th note (house alternates 8/7 frames), because XGM2 plays on frame boundaries.
Output: res/music/{house,trance,pop}.vgm. Deterministic.
"""
import os, struct, math
import numpy as np
from scipy import signal

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'res', 'music')
YM_CLK, PSG_CLK = 7670453, 3579545
YM_FS = YM_CLK / 144.0
SPF = 735                                       # VGM samples (44.1 kHz) per 60 Hz frame
PCM_FS = 13300

NOTE = {'C': 0, 'C#': 1, 'Db': 1, 'D': 2, 'D#': 3, 'Eb': 3, 'E': 4, 'F': 5, 'F#': 6, 'Gb': 6, 'G': 7,
        'G#': 8, 'Ab': 8, 'A': 9, 'A#': 10, 'Bb': 10, 'B': 11}
def m(name):
    """'C#4' -> MIDI number"""
    p = name[:-1]; o = int(name[-1])
    return 12 * (o + 1) + NOTE[p]
def hz(n):
    return 440.0 * 2 ** ((n - 69) / 12)

# ----------------------------------------------------------------------------- FM patches (original)
# op = (DT, MUL, TL, RS, AR, AM, D1R, D2R, D1L, RR), listed S1, S2, S3, S4
CARRIERS = {0: [3], 1: [3], 2: [3], 3: [3], 4: [1, 3], 5: [1, 2, 3], 6: [1, 2, 3], 7: [0, 1, 2, 3]}
PATCH = {
    # round deep-house bass: two FM pairs, the modulators' brightness decays fast
    'bass':   dict(alg=4, fb=5, ams=0, fms=0, ops=[(0, 1, 26, 1, 31, 0, 14, 6, 7, 9), (0, 1, 2, 1, 31, 0, 6, 3, 3, 10),
                                                   (3, 2, 38, 1, 31, 0, 12, 6, 8, 9), (0, 1, 8, 1, 31, 0, 7, 3, 3, 10)]),
    # plucked-string lead for melodies and arps
    'pluck':  dict(alg=4, fb=4, ams=0, fms=0, ops=[(1, 3, 32, 2, 31, 0, 16, 6, 9, 8), (0, 1, 4, 2, 31, 0, 10, 5, 9, 7),
                                                   (7, 1, 30, 2, 31, 0, 14, 6, 9, 8), (0, 2, 12, 2, 31, 0, 11, 5, 10, 7)]),
    # electric-piano-like chord stab: a short bright 'tine' over a mellow body
    'stab':   dict(alg=4, fb=2, ams=0, fms=0, ops=[(0, 14, 48, 2, 31, 0, 20, 8, 15, 9), (0, 1, 6, 1, 31, 0, 9, 4, 6, 7),
                                                   (3, 1, 34, 1, 31, 0, 10, 4, 6, 7), (7, 2, 14, 1, 31, 0, 9, 4, 6, 7)]),
    # slow detuned pad with a little vibrato
    'pad':    dict(alg=5, fb=3, ams=0, fms=2, ops=[(0, 1, 36, 0, 14, 0, 3, 1, 3, 5), (3, 1, 16, 0, 12, 0, 2, 1, 2, 5),
                                                   (7, 2, 22, 0, 11, 0, 2, 1, 2, 5), (0, 1, 18, 0, 13, 0, 2, 1, 2, 5)]),
    # clean sub bass with a soft attack for trance
    'sub':    dict(alg=4, fb=0, ams=0, fms=0, ops=[(0, 1, 40, 1, 31, 0, 10, 4, 8, 9), (0, 1, 4, 1, 31, 0, 9, 4, 6, 9),
                                                   (0, 1, 127, 0, 31, 0, 0, 0, 0, 15), (0, 1, 127, 0, 31, 0, 0, 0, 0, 15)]),
    # warm sustained lead (soft saw-ish) with vibrato
    'lead':   dict(alg=4, fb=6, ams=0, fms=3, ops=[(0, 1, 28, 1, 26, 0, 5, 2, 3, 6), (3, 1, 10, 1, 24, 0, 4, 1, 2, 6),
                                                   (7, 2, 40, 1, 26, 0, 5, 2, 3, 6), (0, 1, 18, 1, 22, 0, 4, 1, 2, 6)]),
    # pop brass/synth lead: brighter, quicker
    'brass':  dict(alg=3, fb=5, ams=0, fms=2, ops=[(0, 1, 30, 1, 25, 0, 6, 2, 3, 7), (0, 2, 36, 1, 25, 0, 6, 2, 3, 7),
                                                   (3, 1, 34, 1, 28, 0, 7, 2, 3, 7), (0, 1, 6, 1, 24, 0, 4, 1, 2, 7)]),
}

# ----------------------------------------------------------------------------- drum synthesis (PCM)
rng = np.random.default_rng(77)
def _t(d): return np.arange(int(d * PCM_FS)) / PCM_FS
def _lp(x, f): return signal.sosfilt(signal.butter(2, f, fs=PCM_FS, output='sos'), x)
def _hp(x, f): return signal.sosfilt(signal.butter(2, f, btype='high', fs=PCM_FS, output='sos'), x)
def _bp(x, a, b): return signal.sosfilt(signal.butter(2, [a, b], btype='band', fs=PCM_FS, output='sos'), x)

def kick(soft=False):
    t = _t(0.42)
    f = 46 + 110 * np.exp(-t / 0.035) + 300 * np.exp(-t / 0.004)    # pitch drop, tuned for a deep thump
    ph = 2 * np.pi * np.cumsum(f) / PCM_FS
    y = np.sin(ph) * np.exp(-t / (0.16 if not soft else 0.11))
    y = np.tanh(1.6 * y) / np.tanh(1.6)
    y += 0.25 * _hp(rng.standard_normal(len(t)), 1500) * np.exp(-t / 0.003)
    return y * (0.75 if soft else 1.0)
def clap():
    t = _t(0.3)
    n = _bp(rng.standard_normal(len(t)), 900, 2800)
    env = np.zeros(len(t))
    for k, d in enumerate((0, 0.011, 0.021, 0.032)):
        tt = np.maximum(0, t - d); env += (t >= d) * np.exp(-tt / (0.006 if k < 3 else 0.09))
    return 0.8 * n * env
def snare():
    t = _t(0.28)
    tone = np.sin(2 * np.pi * 185 * t) * np.exp(-t / 0.05) + 0.5 * np.sin(2 * np.pi * 330 * t) * np.exp(-t / 0.03)
    noise = _hp(rng.standard_normal(len(t)), 1800) * np.exp(-t / 0.075)
    return 0.55 * tone + 0.6 * noise
def hat(open_=False):
    t = _t(0.22 if open_ else 0.06)
    n = _hp(rng.standard_normal(len(t)), 5200)
    n = n + 0.3 * np.sign(np.sin(2 * np.pi * 5900 * t)) * _hp(rng.standard_normal(len(t)), 4000)
    return 0.4 * n * np.exp(-t / (0.07 if open_ else 0.012))
def shaker():
    t = _t(0.07)
    return 0.22 * _bp(rng.standard_normal(len(t)), 3500, 6400) * np.minimum(1, t / 0.012) * np.exp(-t / 0.02)
def tamb():
    t = _t(0.16)
    return 0.3 * _hp(rng.standard_normal(len(t)), 4500) * (1 + 0.6 * np.sin(2 * np.pi * 21 * t)) * np.exp(-t / 0.045)
def crash():
    t = _t(1.2)
    return 0.45 * _hp(rng.standard_normal(len(t)), 3800) * np.exp(-t / 0.4)

VOICE = {'K': kick(), 'k': kick(True), 'C': clap(), 'S': snare(), 'h': hat(), 'O': hat(True), 's': shaker(),
         'T': tamb(), 'X': crash()}

def render_beat(hits, step_frames, gain=1.0):
    """hits: list of (sixteenth 0..3, voice, level); returns unsigned 8-bit PCM one beat long."""
    beat = sum(step_frames)
    n = int(round(beat / 60.0 * PCM_FS))
    y = np.zeros(n + PCM_FS)
    offs = [sum(step_frames[:i]) for i in range(4)]
    for six, v, lv in hits:
        k = int(round(offs[six] / 60.0 * PCM_FS))
        s = VOICE[v]
        y[k:k + len(s)] += lv * s
    y = y[:n]
    y[-60:] *= np.linspace(1, 0, 60)
    y = np.tanh(y * gain * 1.1) * 0.5                       # glue + headroom (peak about half scale)
    q = y * 127 + rng.uniform(-0.5, 0.5, n) + rng.uniform(-0.5, 0.5, n)
    return bytes(np.clip(np.round(q) + 128, 0, 255).astype(np.uint8))

def parse_beat(spec):
    """'K...|..O.|h.h.' style: several 4-char lanes; the char names the voice, case = accent"""
    hits = []
    for lane in spec.split('|'):
        lane = lane.strip()
        for i, c in enumerate(lane):
            if c != '.':
                lv = 0.6 if c in 'hs' else 1.0
                hits.append((i, c, lv))
    return hits

# ----------------------------------------------------------------------------- the song writer
class Song:
    def __init__(self, step_pattern, bars):
        self.sp = step_pattern                       # frames per 16th, repeating (e.g. [8, 7])
        self.bars = bars
        self.ev = {}                                 # frame -> [(order, bytes)]
        self.blocks = []                             # PCM drum blocks
        self.block_id = {}
        self.fm_patch = [None] * 6
        self.fm_on = [False] * 6

    def frame(self, step):
        L = len(self.sp)
        return (step // L) * sum(self.sp) + sum(self.sp[:step % L])

    def at(self, fr, data, order=5):
        self.ev.setdefault(fr, []).append((order, bytes(data)))

    # --- YM2612
    def ym(self, fr, ch, reg, val, order=5):
        port = 0x52 if ch < 3 else 0x53
        self.at(fr, [port, reg + (ch % 3), val & 255], order)

    def ym_global(self, fr, reg, val, order=5):
        self.at(fr, [0x52, reg, val & 255], order)

    def patch(self, fr, ch, name, vol=0):
        p = PATCH[name]
        self.fm_patch[ch] = (name, vol)
        offs = (0, 8, 4, 12)
        for i, op in enumerate(p['ops']):
            dt, mul, tl, rs, ar, am, d1r, d2r, d1l, rr = op
            o = offs[i]
            if i in CARRIERS[p['alg']]:
                tl = min(127, tl + vol)
            for reg, val in ((0x30, (dt << 4) | mul), (0x40, tl), (0x50, (rs << 6) | ar), (0x60, (am << 7) | d1r),
                             (0x70, d2r), (0x80, (d1l << 4) | rr), (0x90, 0)):
                self.ym(fr, ch, reg + o, val, 1)
        self.ym(fr, ch, 0xB0, (p['fb'] << 3) | p['alg'], 1)
        self.ym(fr, ch, 0xB4, 0xC0 | (p['ams'] << 4) | p['fms'], 1)

    def fm_note(self, ch, step, length, note, vel=1.0):
        name, vol = self.fm_patch[ch]
        p = PATCH[name]
        f0, f1 = self.frame(step), self.frame(step + length)
        code = ch if ch < 3 else ch + 1
        self.ym_global(f0, 0x28, code, 2)                       # key off (retrigger)
        att = int(round((1 - vel) * 20))
        offs = (0, 8, 4, 12)
        for i in CARRIERS[p['alg']]:
            self.ym(f0, ch, 0x40 + offs[i], min(127, p['ops'][i][2] + vol + att), 3)
        f = hz(note)
        blk = 0
        while blk < 7 and f * 2 ** (21 - blk) / YM_FS >= 2048:
            blk += 1
        fn = int(round(f * 2 ** (21 - blk) / YM_FS))
        self.ym(f0, ch, 0xA4, (blk << 3) | (fn >> 8), 3)
        self.ym(f0, ch, 0xA0, fn & 255, 3)
        self.ym_global(f0, 0x28, 0xF0 | code, 4)                # key on, all operators
        self.ym_global(max(f0 + 1, f1 - 1), 0x28, code, 0)      # key off a frame before the next step

    # --- PSG
    def psg_note(self, ch, step, length, note, vol=0.5, decay=0.0):
        f0, f1 = self.frame(step), self.frame(step + length)
        n = max(1, min(1023, int(round(PSG_CLK / (32 * hz(note))))))
        self.at(f0, [0x50, 0x80 | (ch << 5) | (n & 15)], 3)
        self.at(f0, [0x50, (n >> 4) & 63], 3)
        for fr in range(f0, f1):
            lv = vol * math.exp(-(fr - f0) * decay) if decay else vol
            if fr == f1 - 1:
                lv = 0
            att = 15 if lv <= 0.01 else max(0, min(15, int(round(-20 * math.log10(lv) / 2))))
            self.at(fr, [0x50, 0x90 | (ch << 5) | att], 4)

    # --- drums
    def drum(self, beat_index, spec, gain=1.0):
        if not spec:
            return
        key = (spec, gain)
        if key not in self.block_id:
            bf = [self.sp[(beat_index * 4 + i) % len(self.sp)] for i in range(4)]
            self.block_id[key] = len(self.blocks)
            self.blocks.append(render_beat(parse_beat(spec), bf, gain))
        fr = self.frame(beat_index * 4)
        self.at(fr, [0x95, 0x00] + list(struct.pack('<H', self.block_id[key])) + [0x00], 6)

    def write(self, path, loop_bar=0):
        total_frames = self.frame(self.bars * 16)
        init = bytearray()
        for b in self.blocks:
            init += bytes([0x67, 0x66, 0x00]) + struct.pack('<I', len(b)) + b
        init += bytes([0x52, 0x22, 0x0B])                       # LFO on (5.56 Hz) for the vibrato patches
        init += bytes([0x52, 0x27, 0x00, 0x52, 0x2B, 0x80])
        init += bytes([0x90, 0x00, 0x02, 0x00, 0x2A, 0x91, 0x00, 0x00, 0x01, 0x00, 0x92, 0x00]) + struct.pack('<I', PCM_FS)
        for ch in range(4):                                     # PSG silent
            init += bytes([0x50, 0x90 | (ch << 5) | 15])
        body = bytearray()
        loop_frame = self.frame(loop_bar * 16)
        loop_pos = None
        for fr in range(total_frames):
            if fr == loop_frame:
                loop_pos = len(init) + len(body)
            for _, d in sorted(self.ev.get(fr, []), key=lambda e: e[0]):
                body += d
            body += b'\x62'                                     # wait one 60 Hz frame (735 samples)
        body += b'\x66'
        data = init + body
        h = bytearray(0x100)
        h[0:4] = b'Vgm '
        struct.pack_into('<I', h, 0x04, 0x100 + len(data) - 4)
        struct.pack_into('<I', h, 0x08, 0x161)
        struct.pack_into('<I', h, 0x0C, PSG_CLK)
        struct.pack_into('<I', h, 0x18, total_frames * SPF)
        struct.pack_into('<I', h, 0x1C, 0x100 + loop_pos - 0x1C)
        struct.pack_into('<I', h, 0x20, (total_frames - loop_frame) * SPF)
        struct.pack_into('<I', h, 0x24, 60)
        struct.pack_into('<H', h, 0x28, 0x0009); h[0x2A] = 16
        struct.pack_into('<I', h, 0x2C, YM_CLK)
        struct.pack_into('<I', h, 0x34, 0x100 - 0x34)
        with open(path, 'wb') as f:
            f.write(h + data)
        pcm = sum(len(b) for b in self.blocks)
        return total_frames, pcm

def melody(song, ch, bar0, bars_notes, vel=1.0, transpose=0, psg=None):
    """bars_notes: list (one per bar) of [(step, note name, length)]"""
    for b, notes in enumerate(bars_notes):
        for st, nm, ln in notes:
            if psg is None:
                song.fm_note(ch, (bar0 + b) * 16 + st, ln, m(nm) + transpose, vel)
            else:
                song.psg_note(psg[0], (bar0 + b) * 16 + st, ln, m(nm) + transpose, psg[1], psg[2])

# ----------------------------------------------------------------------------- 1. house
def house():
    s = Song([8, 7], 48)
    s.patch(0, 0, 'bass', 0); s.patch(0, 1, 'pluck', 4)
    for ch in (2, 3, 4):
        s.patch(0, ch, 'stab', 10)
    prog = [('D2', ['F4', 'C5', 'E5']), ('G2', ['F4', 'B4', 'E5']), ('C2', ['E4', 'B4', 'D5']), ('A1', ['C4', 'G4', 'B4'])]
    bass_pat = [(0, 0, 2), (3, 0, 1), (6, 12, 1), (8, 0, 2), (11, 7, 1), (14, 12, 2)]
    stab_pat = [(3, 2), (6, 2), (10, 2), (14, 2)]
    tune = [[(0, 'A4', 2), (3, 'C5', 2), (6, 'D5', 3), (10, 'C5', 1), (11, 'A4', 2), (14, 'G4', 2)],
            [(0, 'F4', 2), (3, 'G4', 2), (6, 'B4', 2), (8, 'D5', 4), (14, 'C5', 2)],
            [(0, 'E5', 3), (3, 'D5', 2), (6, 'B4', 2), (8, 'C5', 4), (12, 'G4', 2), (14, 'A4', 2)],
            [(0, 'C5', 2), (2, 'A4', 2), (4, 'G4', 2), (6, 'E4', 4), (12, 'G4', 1), (13, 'A4', 3)]]
    B = {'k': 'K...', 'kh': 'K...|..O.', 'khs': 'K...|..O.|.s.s', 'khsc': 'K...|C.O.|.s.s',
         'hs': '..O.|.s.s', 'fill': 'K...|CCCC|.s.s', 'kX': 'K...|X...'}
    sec = (['intro'] * 4 + ['A'] * 8 + ['B'] * 8 + ['break'] * 4 + ['A'] * 8 + ['B'] * 8 + ['outro'] * 8)
    for bar, name in enumerate(sec):
        root, chord = prog[bar % 4]
        if name == 'break' and (bar == 0 or sec[bar - 1] != 'break'):
            for ch in (2, 3, 4): s.patch(s.frame(bar * 16), ch, 'pad', 6)
        if name != 'break' and bar > 0 and sec[bar - 1] == 'break':
            for ch in (2, 3, 4): s.patch(s.frame(bar * 16), ch, 'stab', 10)
        # drums
        for bt in range(4):
            if name == 'intro':
                spec = B['k'] if bar < 2 else B['kh']
            elif name == 'break':
                spec = B['hs'] if bar >= 22 else ''
            else:
                spec = B['khsc'] if bt % 2 else B['khs']
                if bt == 0 and sec[bar - 1] in ('break', 'intro') and name != 'outro':
                    spec = B['kX']
                if bt == 3 and bar % 8 == 7 and name != 'outro':
                    spec = B['fill']
            if name == 'outro' and bar >= 44:
                spec = B['kh'] if bar < 46 else B['k']
            s.drum(bar * 4 + bt, spec)
        # bass
        if name != 'break':
            for st, iv, ln in bass_pat:
                s.fm_note(0, bar * 16 + st, ln, m(root) + 12 + iv, 0.95 if st in (0, 8) else 0.8)
        # chords
        if name == 'break':
            for i, ch in enumerate((2, 3, 4)):
                s.fm_note(ch, bar * 16, 16, m(chord[i]), 0.9)
        elif name in ('A', 'B', 'outro'):
            for st, ln in stab_pat:
                for i, ch in enumerate((2, 3, 4)):
                    s.fm_note(ch, bar * 16 + st, ln, m(chord[i]), 0.85 if st != 14 else 0.7)
        # melody (pluck) and PSG sparkle
        if name == 'B':
            k = (bar - (4 if bar < 24 else 28)) % 4
            melody(s, 1, bar, [tune[k]], 0.95)
            melody(s, None, bar, [[(st + 1, nm, 1) for st, nm, ln in tune[k]]], transpose=12, psg=(0, 0.18, 0.25))
        if name in ('break', 'outro'):
            for st in range(0, 16, 2):
                s.psg_note(1, bar * 16 + st, 2, m(chord[(st // 2) % 3]) + 12, 0.2, 0.18)
    return s

# ----------------------------------------------------------------------------- 2. relaxing trance
def trance():
    s = Song([7], 56)
    s.patch(0, 0, 'sub', 2); s.patch(0, 1, 'pluck', 8)
    s.patch(0, 2, 'pad', 4); s.patch(0, 3, 'pad', 4); s.patch(0, 4, 'lead', 6)
    prog = [('B1', ['F#4', 'B4', 'D5']), ('G1', ['G4', 'B4', 'D5']), ('D2', ['F#4', 'A4', 'D5']), ('A1', ['E4', 'A4', 'C#5'])]
    lead = [[(0, 'F#5', 8), (8, 'E5', 4), (12, 'D5', 4)], [(0, 'D5', 6), (6, 'E5', 2), (8, 'F#5', 8)],
            [(0, 'G5', 8), (8, 'F#5', 4), (12, 'E5', 4)], [(0, 'D5', 12), (12, 'B4', 4)],
            [(0, 'A4', 8), (8, 'D5', 4), (12, 'E5', 4)], [(0, 'F#5', 12), (12, 'A5', 4)],
            [(0, 'G5', 4), (4, 'F#5', 4), (8, 'E5', 8)], [(0, 'C#5', 8), (8, 'E5', 8)]]
    arp_idx = [0, 1, 2, 3, 2, 1, 0, 1, 2, 3, 4, 3, 2, 1, 2, 1]
    B = {'k': 'K...', 'kh': 'K...|..O.', 'khc': 'K...|C.O.|h.h.', 'kh16': 'K...|..O.|h.h.', 'h': '..O.|h.h.',
         'kX': 'K...|X...'}
    sec = ['intro'] * 8 + ['A'] * 8 + ['B'] * 16 + ['down'] * 8 + ['C'] * 16
    for bar, name in enumerate(sec):
        root, chord = prog[(bar // 2) % 4]
        for bt in range(4):
            if name == 'intro':
                spec = B['k'] if bar < 4 else B['kh']
            elif name == 'down':
                spec = B['h'] if bar >= 36 else ''
            elif name == 'A':
                spec = B['kh16']
            else:
                spec = B['khc'] if bt % 2 else B['kh16']
            if bt == 0 and bar > 0 and sec[bar - 1] != name and name in ('A', 'B', 'C'):
                spec = B['kX']
            s.drum(bar * 4 + bt, spec, 0.9)
        if name != 'down':                                       # rolling offbeat bass
            for bt in range(4):
                for k in (1, 2, 3):
                    s.fm_note(0, bar * 16 + bt * 4 + k, 1, m(root) + 12, 0.95 if k == 2 else 0.75)
        if bar % 2 == 0:                                         # pads: two voices, two bars each
            s.fm_note(2, bar * 16, 32, m(chord[0]), 0.85)
            s.fm_note(3, bar * 16, 32, m(chord[2]), 0.8)
            s.psg_note(2, bar * 16, 32, m(chord[1]), 0.12)
        if name in ('A', 'B', 'down', 'C'):                      # plucked arpeggio + PSG echo 3 steps later
            tones = [m(chord[0]), m(chord[1]), m(chord[2]), m(chord[0]) + 12, m(chord[1]) + 12]
            for st in range(16):
                n = tones[arp_idx[st]]
                s.fm_note(1, bar * 16 + st, 1, n, 0.75 if st % 4 else 0.95)
                if name != 'A' or bar >= 12:
                    s.psg_note(0, bar * 16 + st + 3, 1, n + 12, 0.1, 0.3)
        if name in ('B', 'C'):
            k = (bar - (16 if name == 'B' else 40)) % 8
            melody(s, 4, bar, [lead[k]], 0.9)
        if name == 'down' and bar >= 36:
            k = (bar - 32) % 8
            melody(s, None, bar, [lead[k]], psg=(1, 0.16, 0.0))
    return s

# ----------------------------------------------------------------------------- 3. pop
def pop():
    s = Song([8], 44)
    s.patch(0, 0, 'bass', 2); s.patch(0, 1, 'brass', 4)
    s.patch(0, 2, 'stab', 8); s.patch(0, 3, 'stab', 8); s.patch(0, 4, 'pad', 8)
    V = [('A1', ['C4', 'E4', 'A4']), ('F1', ['C4', 'F4', 'A4']), ('C2', ['C4', 'E4', 'G4']), ('G1', ['B3', 'D4', 'G4'])]
    P = [('D2', ['D4', 'F4', 'A4']), ('E2', ['E4', 'G4', 'B4']), ('F1', ['C4', 'F4', 'A4']), ('G1', ['D4', 'G4', 'B4'])]
    C = [('F1', ['C4', 'F4', 'A4']), ('G1', ['D4', 'G4', 'B4']), ('C2', ['E4', 'G4', 'C5']), ('A1', ['E4', 'A4', 'C5'])]
    verse = [[(0, 'E5', 2), (2, 'E5', 2), (4, 'D5', 2), (6, 'C5', 2), (8, 'D5', 4), (12, 'E5', 2), (14, 'C5', 2)],
             [(0, 'A4', 4), (4, 'C5', 2), (6, 'A4', 2), (8, 'F5', 6), (14, 'E5', 2)],
             [(0, 'E5', 2), (2, 'G5', 2), (4, 'E5', 2), (6, 'D5', 2), (8, 'C5', 4), (12, 'D5', 2), (14, 'E5', 2)],
             [(0, 'D5', 6), (6, 'B4', 2), (8, 'G4', 6)]]
    verse_end = [(0, 'D5', 4), (4, 'E5', 2), (6, 'F5', 2), (8, 'G5', 8)]
    pre = [[(0, 'D5', 4), (4, 'E5', 4), (8, 'F5', 4), (12, 'E5', 4)], [(0, 'E5', 4), (4, 'F5', 4), (8, 'G5', 8)],
           [(0, 'A5', 4), (4, 'G5', 4), (8, 'F5', 4), (12, 'A5', 4)], [(0, 'B5', 8), (8, 'G5', 8)]]
    chorus = [[(0, 'A5', 3), (3, 'G5', 3), (6, 'F5', 2), (8, 'G5', 4), (12, 'A5', 4)],
              [(0, 'B5', 3), (3, 'A5', 3), (6, 'G5', 2), (8, 'D5', 8)],
              [(0, 'E5', 2), (2, 'G5', 2), (4, 'C6', 4), (8, 'B5', 2), (10, 'A5', 2), (12, 'G5', 4)],
              [(0, 'A5', 6), (6, 'G5', 2), (8, 'E5', 8)],
              [(0, 'A5', 3), (3, 'G5', 3), (6, 'F5', 2), (8, 'G5', 4), (12, 'A5', 4)],
              [(0, 'B5', 3), (3, 'C6', 3), (6, 'D6', 2), (8, 'B5', 8)],
              [(0, 'C6', 4), (4, 'G5', 4), (8, 'E5', 4), (12, 'G5', 4)],
              [(0, 'A5', 8), (8, 'G5', 4), (12, 'E5', 4)]]
    B = {'kH': 'K...|h.h.', 'sH': 'S...|h.h.', 'kHk': 'K.K.|h.h.', 'sHk': 'S..k|h.h.', 'sHT': 'S...|h.O.|T.T.',
         'kHT': 'K...|h.h.|..T.', 'kX': 'K...|X...', 'fill': 'SSSS'}
    sec = ['intro'] * 4 + ['verse'] * 8 + ['pre'] * 4 + ['chorus'] * 8 + ['verse'] * 8 + ['chorus'] * 8 + ['outro'] * 4
    stab = [(0, 2), (3, 2), (6, 2), (8, 2), (11, 2), (14, 2)]
    for bar, name in enumerate(sec):
        first = bar == 0 or sec[bar - 1] != name
        if name in ('verse', 'intro', 'outro'):
            root, chord = V[bar % 4]
        elif name == 'pre':
            root, chord = P[bar % 4]
        else:
            root, chord = C[bar % 4]
        ch_ = name == 'chorus'
        for bt in range(4):
            if name == 'intro':
                spec = B['kH'] if bt % 2 == 0 else B['sH']
                if bar < 2: spec = B['kH'] if bt % 2 == 0 else ''
            elif ch_:
                spec = [B['kHT'], B['sHT'], B['kHk'], B['sHT']][bt]
            else:
                spec = [B['kH'], B['sH'], B['kHk'], B['sHk']][bt]
            if bt == 0 and first and name in ('chorus', 'verse') and bar > 4:
                spec = B['kX']
            if bt == 3 and bar + 1 < len(sec) and sec[bar + 1] == 'chorus' and name != 'chorus':
                spec = B['fill']
            if name == 'outro' and bar == 43 and bt > 0:
                spec = ''
            s.drum(bar * 4 + bt, spec)
        # bass: 8ths with a push into the next bar
        for st in range(0, 16, 2):
            if name == 'outro' and bar == 43 and st > 0: break
            iv = 12 if st in (6, 14) else 0
            s.fm_note(0, bar * 16 + st, 2, m(root) + 12 + iv, 0.9 if st % 4 == 0 else 0.75)
        if name != 'intro' or bar >= 2:
            for st, ln in stab:
                if name == 'outro' and bar == 43 and st > 0: break
                s.fm_note(2, bar * 16 + st, ln, m(chord[1]), 0.8)
                s.fm_note(3, bar * 16 + st, ln, m(chord[2]), 0.8)
        if ch_ or name == 'pre':
            s.fm_note(4, bar * 16, 16, m(chord[0]), 0.8)
        if name == 'verse':
            k = (bar - (4 if bar < 16 else 24)) % 8
            melody(s, 1, bar, [verse_end if k == 7 else verse[k % 4]], 0.9)
        elif name == 'pre':
            melody(s, 1, bar, [pre[bar - 12]], 0.95)
        elif ch_:
            k = (bar - (16 if bar < 24 else 32)) % 8
            melody(s, 1, bar, [chorus[k]], 1.0)
            melody(s, None, bar, [[(st, nm, ln) for st, nm, ln in chorus[k]]], transpose=-12, psg=(1, 0.12, 0.02))
        if name in ('intro', 'outro', 'verse'):
            for st in range(0, 16, 4):
                s.psg_note(0, bar * 16 + st + 2, 1, m(chord[2]) + 12, 0.14, 0.35)
    return s

# ----------------------------------------------------------------------------- 4. lounge jazz
def lounge():
    s = Song([9], 32)                                   # 100 BPM
    s.patch(0, 0, 'bass', 4); s.patch(0, 1, 'lead', 8)
    for ch in (2, 3, 4): s.patch(0, ch, 'stab', 12)
    prog = [('G2', ['F4', 'Bb4', 'D5']), ('C2', ['E4', 'Bb4', 'D5']), ('F2', ['E4', 'A4', 'C5']), ('D2', ['F4', 'A4', 'C5'])]
    walk = [0, 3, 5, 7]                                 # walking bass steps over each chord
    tune = [[(0, 'D5', 4), (6, 'F5', 2), (8, 'E5', 4), (12, 'D5', 4)],
            [(0, 'C5', 6), (8, 'Bb4', 2), (10, 'D5', 2), (12, 'E5', 4)],
            [(0, 'F5', 8), (10, 'E5', 2), (12, 'C5', 4)],
            [(0, 'A4', 4), (4, 'C5', 2), (8, 'D5', 8)]]
    for bar in range(32):
        root, chord = prog[bar % 4]
        for bt in range(4):
            s.drum(bar * 4 + bt, ('k...|h..h' if bt % 2 == 0 else 's...|h..h') if bar >= 2 else 'h..h', 0.7)
        for i, st in enumerate((0, 4, 8, 12)):
            s.fm_note(0, bar * 16 + st, 4, m(root) + 12 + walk[i], 0.85)
        for st, ln in ((2, 3), (10, 4)):
            for i, ch in enumerate((2, 3, 4)):
                s.fm_note(ch, bar * 16 + st, ln, m(chord[i]), 0.75)
        if 8 <= bar < 28:
            melody(s, 1, bar, [tune[bar % 4]], 0.85)
        if bar >= 28 or bar < 4:
            s.psg_note(0, bar * 16 + 6, 2, m(chord[2]) + 12, 0.1, 0.3)
    return s

# ----------------------------------------------------------------------------- 5. funk / disco
def funk():
    s = Song([8], 32)                                   # 112.5 BPM
    s.patch(0, 0, 'bass', 0); s.patch(0, 1, 'brass', 4)
    for ch in (2, 3, 4): s.patch(0, ch, 'stab', 8)
    prog = [('E2', ['D4', 'G4', 'B4']), ('E2', ['D4', 'G4', 'B4']), ('A2', ['C#4', 'G4', 'B4']), ('A2', ['C#4', 'G4', 'B4'])]
    bass = [(0, 0, 1), (2, 12, 1), (3, 0, 1), (6, 12, 1), (7, 10, 1), (8, 0, 1), (10, 12, 1), (12, 7, 1), (14, 12, 1), (15, 10, 1)]
    tune = [[(0, 'B4', 2), (2, 'D5', 2), (4, 'E5', 3), (8, 'G5', 2), (10, 'E5', 2), (12, 'D5', 4)],
            [(0, 'B4', 3), (4, 'A4', 2), (6, 'G4', 2), (8, 'E4', 6)],
            [(0, 'C#5', 2), (2, 'E5', 2), (4, 'G5', 3), (8, 'A5', 2), (10, 'G5', 2), (12, 'E5', 4)],
            [(0, 'D5', 3), (4, 'B4', 2), (6, 'A4', 2), (8, 'B4', 6)]]
    for bar in range(32):
        root, chord = prog[bar % 4]
        for bt in range(4):
            spec = 'K...|..O.' if bar < 2 else ('K...|C.O.|h.h.' if bt % 2 else 'K...|..O.|h.h.')
            if bt == 3 and bar % 8 == 7: spec = 'K...|CCCC'
            s.drum(bar * 4 + bt, spec)
        if bar >= 2:
            for st, iv, ln in bass:
                s.fm_note(0, bar * 16 + st, ln, m(root) + 12 + iv, 0.95 if st in (0, 8) else 0.8)
        for st in (2, 6, 11, 14):
            for i, ch in enumerate((2, 3, 4)):
                s.fm_note(ch, bar * 16 + st, 1, m(chord[i]), 0.8)
        if 8 <= bar < 16 or 20 <= bar < 30:
            melody(s, 1, bar, [tune[bar % 4]], 0.9)
        if 16 <= bar < 20:
            for st in range(0, 16, 2):
                s.psg_note(1, bar * 16 + st, 1, m(chord[(st // 2) % 3]) + 12, 0.18, 0.3)
    return s

# ----------------------------------------------------------------------------- 6. drum and bass
def dnb():
    s = Song([5], 48)                                   # 180 BPM
    s.patch(0, 0, 'sub', 0); s.patch(0, 1, 'pluck', 6)
    for ch in (2, 3, 4): s.patch(0, ch, 'pad', 8)
    prog = [('D2', ['F4', 'A4', 'D5']), ('Bb1', ['F4', 'Bb4', 'D5']), ('G1', ['G4', 'Bb4', 'D5']), ('A1', ['E4', 'A4', 'C#5'])]
    brk = ['K...|h.h.', 'S...|h.h.', '..K.|h.h.', 'S...|h.hh']
    arp = [0, 2, 1, 2]
    for bar in range(48):
        root, chord = prog[(bar // 2) % 4]
        sec = 'intro' if bar < 8 else 'drop' if bar < 40 else 'outro'
        for bt in range(4):
            spec = brk[bt] if sec == 'drop' else ('h.h.' if sec == 'intro' and bar < 4 else brk[bt].split('|')[1] if sec == 'outro' else brk[bt])
            if sec == 'drop' and bar % 8 == 7 and bt == 3: spec = 'S.SS|h.hh'
            if bar == 8 and bt == 0: spec = 'K...|X...'
            s.drum(bar * 4 + bt, spec)
        if bar % 2 == 0:
            for i, ch in enumerate((2, 3, 4)):
                s.fm_note(ch, bar * 16, 32, m(chord[i]), 0.85)
        if sec == 'drop':
            s.fm_note(0, bar * 16, 10, m(root) + 12, 1.0)
            s.fm_note(0, bar * 16 + 10, 6, m(root) + 12 + (7 if bar % 2 else 0), 0.9)
            if bar >= 16:
                for st in range(0, 16, 2):
                    s.fm_note(1, bar * 16 + st, 2, m(chord[arp[(st // 2) % 4]]) + 12, 0.8)
        else:
            s.psg_note(0, bar * 16, 8, m(chord[2]) + 12, 0.12, 0.2)
    return s

# ----------------------------------------------------------------------------- 7. ambient
def ambient():
    s = Song([12], 24)                                  # 75 BPM, no drums
    s.patch(0, 0, 'sub', 10); s.patch(0, 1, 'pluck', 10)
    for ch in (2, 3, 4): s.patch(0, ch, 'pad', 4)
    prog = [('C2', ['E4', 'G4', 'D5']), ('A1', ['E4', 'G4', 'C5']), ('F1', ['F4', 'A4', 'E5']), ('G1', ['D4', 'G4', 'B4'])]
    for bar in range(24):
        root, chord = prog[(bar // 2) % 4]
        if bar % 2 == 0:
            for i, ch in enumerate((2, 3, 4)):
                s.fm_note(ch, bar * 16, 32, m(chord[i]), 0.8)
            s.fm_note(0, bar * 16, 32, m(root) + 12, 0.7)
        if bar >= 4:
            for st in (0, 6, 10):
                s.fm_note(1, bar * 16 + st, 6, m(chord[(st // 4 + bar) % 3]) + 12, 0.6)
        for bt in range(4):
            s.drum(bar * 4 + bt, 's...' if bar >= 8 else '', 0.35)
        for st in (3, 11):
            s.psg_note((bar + st) % 3, bar * 16 + st, 4, m(chord[(bar + st) % 3]) + 24, 0.08, 0.15)
    return s

TRACKS = [('house', 'house', 0), ('trance', 'trance', 0), ('pop', 'pop', 0), ('lounge', 'lounge', 0),
          ('funk', 'funk', 0), ('dnb', 'dnb', 0), ('ambient', 'ambient', 0)]

def main():
    os.makedirs(OUT, exist_ok=True)
    import sys
    only = sys.argv[1:]
    for name, fn, loop in TRACKS:
        if only and name not in only: continue
        s = globals()[fn]()
        fr, pcm = s.write(os.path.join(OUT, name + '.vgm'), loop)
        print('%-6s %d bars, %d frames (%d:%02d), %d drum blocks, %d PCM bytes' %
              (name, s.bars, fr, fr // 3600, fr // 60 % 60, len(s.blocks), pcm))

if __name__ == '__main__':
    main()
