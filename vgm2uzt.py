#!/usr/bin/env python3
"""
vgm2uzt.py - convert NES (2A03 APU) music logged as VGM / VGZ into UzeTracker songs (.uzt).

The APU register writes in the VGM are played through a model of the 2A03's sound
registers (frame sequencer, envelopes, length counters, sweep units, the triangle's
linear counter, DMC sample starts) and sampled once per NES frame. Each channel's notes,
volume envelopes, duty cycles, arpeggios and pitch steps then become UzeTracker patches
and pattern notes:

    NES pulse 1  -> Uzebox channel 1      NES triangle -> channel 3
    NES pulse 2  -> Uzebox channel 2      NES noise    -> channel 4 (noise)
    NES DMC samples -> channel 4 as noise drums shaped like each sample

The song keeps the VGM's loop point as its restart position, and plays at the NES
frame rate (tempo 150 = 60 ticks a second for NTSC, 125 = 50 for PAL).

Usage:
    python3 vgm2uzt.py song.vgz                      # writes song.uzt
    python3 vgm2uzt.py song.vgz -o SONG.UZT --volume 80 --mute 4

Needs sid2uze.py (same folder) for the .uzt writer.
"""
import argparse, gzip, math, os, struct, sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sid2uze as S

VGM_RATE = 44100

# ------------------------------------------------------------------ VGM file
def gd3_tags(d):
    off = struct.unpack('<I', d[0x14:0x18])[0]
    if not off: return {}
    g = 0x14 + off
    if d[g:g + 4] != b'Gd3 ': return {}
    n = struct.unpack('<I', d[g + 8:g + 12])[0]
    parts = d[g + 12:g + 12 + n].decode('utf-16le', 'replace').split('\0')
    names = ('title', 'title_jp', 'game', 'game_jp', 'system', 'system_jp', 'author', 'author_jp',
             'date', 'ripper', 'notes')
    return {k: v for k, v in zip(names, parts)}

# bytes after the command byte, for the commands of other chips (skipped)
def cmd_len(c):
    if c in (0x4F, 0x50): return 1
    if 0x51 <= c <= 0x5F or 0xA0 <= c <= 0xBF or 0x40 <= c <= 0x4E: return 2
    if 0xC0 <= c <= 0xDF: return 3
    if 0xE0 <= c <= 0xFF: return 4
    if 0x30 <= c <= 0x3F: return 1
    return {0x90: 4, 0x91: 4, 0x92: 5, 0x93: 10, 0x94: 1, 0x95: 4}.get(c)

def read_vgm(path):
    """-> dict(clock, pal, writes=[(sample, reg, value)], loop (sample or None), total
    (samples), tags, dmc_ram (64 KB bytearray of $0000-$FFFF), other_chips)."""
    d = open(path, 'rb').read()
    if d[:2] == b'\x1f\x8b': d = gzip.decompress(d)
    if d[:4] != b'Vgm ': raise SystemExit('%s: not a VGM file' % path)
    ver = struct.unpack('<I', d[8:12])[0]
    clock = struct.unpack('<I', d[0x84:0x88])[0] if ver >= 0x161 and len(d) >= 0x88 else 0
    if not clock & 0x3FFFFFFF:
        raise SystemExit('%s: no NES APU in this VGM (it is for another sound chip)' % path)
    fds = bool(clock & 0x80000000)
    clock &= 0x3FFFFFFF
    data = 0x34 + struct.unpack('<I', d[0x34:0x38])[0] if ver >= 0x150 else 0x40
    if data == 0x34: data = 0x40
    loop_rel = struct.unpack('<I', d[0x1C:0x20])[0]
    loop_off = 0x1C + loop_rel if loop_rel else None
    writes, t, i, loop_t = [], 0, data, None
    dmc_ram = bytearray(0x10000)
    other = Counter()
    while i < len(d):
        if i == loop_off: loop_t = t
        c = d[i]
        if c == 0xB4:
            a, v = d[i + 1], d[i + 2]
            if a & 0x80: other['second NES APU'] += 1
            elif a < 0x20: writes.append((t, a, v))
            else: other['FDS sound'] += 1
            i += 3
        elif c == 0x61: t += d[i + 1] | d[i + 2] << 8; i += 3
        elif c == 0x62: t += 735; i += 1
        elif c == 0x63: t += 882; i += 1
        elif 0x70 <= c <= 0x7F: t += c - 0x6F; i += 1
        elif 0x80 <= c <= 0x8F: t += c - 0x80; i += 1; other['YM2612 PCM'] += 1
        elif c == 0x66: break
        elif c == 0x67:
            typ, n = d[i + 2], struct.unpack('<I', d[i + 3:i + 7])[0] & 0x7FFFFFFF
            blk = d[i + 7:i + 7 + n]
            if typ == 0xC2 and n >= 2:          # NES APU RAM: start address, then the bytes
                a = blk[0] | blk[1] << 8
                body = blk[2:][:0x10000 - a]
                dmc_ram[a:a + len(body)] = body
            i += 7 + n
        elif c == 0x68: i += 12
        else:
            n = cmd_len(c)
            if n is None: raise SystemExit('%s: unknown VGM command 0x%02X at 0x%X' % (path, c, i))
            if c not in (0x4F, 0x50) and not 0x30 <= c <= 0x3F: other['other chips'] += 1
            i += 1 + n
    pal = clock < 1700000
    return dict(clock=clock, pal=pal, fds=fds, writes=writes, loop=loop_t, total=t,
                tags=gd3_tags(d), dmc_ram=dmc_ram, other=other)

# ------------------------------------------------------------------ 2A03 APU registers
LENGTHS = [10, 254, 20, 2, 40, 4, 80, 6, 160, 8, 60, 10, 14, 12, 26, 14,
           12, 16, 24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30]
NOISE_NTSC = [4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068]
NOISE_PAL = [4, 8, 14, 30, 60, 88, 118, 148, 188, 236, 354, 472, 708, 944, 1890, 3778]
DMC_NTSC = [428, 380, 340, 320, 286, 254, 226, 214, 190, 160, 142, 128, 106, 84, 72, 54]
DMC_PAL = [398, 354, 316, 298, 276, 236, 210, 198, 176, 148, 132, 118, 98, 78, 66, 50]

class Envelope:
    def __init__(self): self.start = False; self.div = 0; self.decay = 0
    def clock(self, loop, period):
        if self.start:
            self.start = False; self.decay = 15; self.div = period
        elif self.div: self.div -= 1
        else:
            self.div = period
            if self.decay: self.decay -= 1
            elif loop: self.decay = 15

class Pulse:
    def __init__(self, ones):
        self.ones = ones           # pulse 1 negates with ones' complement
        self.r = [0, 0, 0, 0]; self.timer = 0; self.length = 0; self.env = Envelope()
        self.sw_div = 0; self.sw_reload = False
    def target(self):
        ch = self.timer >> (self.r[1] & 7)
        if self.r[1] & 8: return self.timer - ch - (1 if self.ones else 0)
        return self.timer + ch
    def muted(self): return self.timer < 8 or self.target() > 0x7FF
    def volume(self):
        return self.r[0] & 15 if self.r[0] & 0x10 else self.env.decay
    def quarter(self): self.env.clock(self.r[0] & 0x20, self.r[0] & 15)
    def half(self):
        if self.length and not self.r[0] & 0x20: self.length -= 1
        sw = self.r[1]
        if self.sw_div == 0 and sw & 0x80 and sw & 7 and not self.muted():
            self.timer = max(0, self.target())
        if self.sw_div == 0 or self.sw_reload:
            self.sw_div = (sw >> 4) & 7; self.sw_reload = False
        else: self.sw_div -= 1

class Triangle:
    def __init__(self):
        self.r = [0, 0, 0, 0]; self.timer = 0; self.length = 0; self.lin = 0; self.lin_reload = False
    def quarter(self):
        if self.lin_reload: self.lin = self.r[0] & 0x7F
        elif self.lin: self.lin -= 1
        if not self.r[0] & 0x80: self.lin_reload = False
    def half(self):
        if self.length and not self.r[0] & 0x80: self.length -= 1

class Noise:
    def __init__(self):
        self.r = [0, 0, 0, 0]; self.length = 0; self.env = Envelope()
    def volume(self):
        return self.r[0] & 15 if self.r[0] & 0x10 else self.env.decay
    def quarter(self): self.env.clock(self.r[0] & 0x20, self.r[0] & 15)
    def half(self):
        if self.length and not self.r[0] & 0x20: self.length -= 1

def run_apu(vgm, fps):
    """Plays the register writes and samples the channels once per NES frame.
    Returns per frame: dict(p=[pulse1, pulse2], t=triangle, n=noise, dmc=[starts]), each
    channel (audible, volume 0-15, period / noise index, duty / mode, retrig, hi_written)."""
    clock = vgm['clock']
    cyc = clock / VGM_RATE                       # CPU cycles per VGM sample
    spf = VGM_RATE / fps                         # VGM samples per NES frame
    writes = vgm['writes']
    # frame boundaries in the quietest spot of the driver's update cycle, so one
    # update's writes don't straddle two frames
    hist = Counter(int((t % spf) / spf * 64) for t, a, v in writes)
    best, bestlen = 0, -1
    for k in range(64):
        n = 0
        while n < 64 and not hist[(k + n) % 64]: n += 1
        if n > bestlen: best, bestlen = k, n
    phase = ((best + bestlen / 2) % 64) / 64 * spf
    nframes = int((vgm['total'] - phase) // spf) + 1
    p1, p2, tri, noi = Pulse(True), Pulse(False), Triangle(), Noise()
    pulses = (p1, p2)
    # channels start enabled: some VGMs (Castlevania's Vampire Killer) were logged after the
    # game set $4015 and never write it; a VGM that does write it does so before any note
    enabled = 0x0F
    dmc_rate, dmc_addr, dmc_len, dmc_loop = 0, 0xC000, 1, False
    dmc_until = -1.0                             # CPU cycle the current sample ends
    rates = DMC_PAL if vgm['pal'] else DMC_NTSC
    # frame sequencer (in CPU cycles)
    seq_mode5 = False; seq_t0 = 0.0; seq_step = 0
    STEPS4 = (7457, 14913, 22371, 29829); STEPS5 = (7457, 14913, 22371, 29829, 37281)
    def next_seq():
        steps = STEPS5 if seq_mode5 else STEPS4
        per = 37282 if seq_mode5 else 29830
        k = seq_step
        return seq_t0 + (k // len(steps)) * per + steps[k % len(steps)]
    def clock_seq():
        nonlocal seq_step
        steps = STEPS5 if seq_mode5 else STEPS4
        k = seq_step % len(steps)
        seq_step += 1
        if seq_mode5 and k == 3: return
        for c in (p1, p2, tri, noi): c.quarter()
        if (not seq_mode5 and k in (1, 3)) or (seq_mode5 and k in (1, 4)):
            for c in (p1, p2, tri, noi): c.half()
    frames = []
    wi = 0
    flags = None
    def new_flags():
        return dict(retrig=[False] * 4, hi=[None] * 4, dmc=[])
    for f in range(nframes):
        end_t = phase + (f + 1) * spf
        flags = new_flags()
        while True:
            nt = writes[wi][0] if wi < len(writes) else None
            if nt is not None and nt >= end_t: nt = None
            ncyc = nt * cyc if nt is not None else end_t * cyc
            while next_seq() <= ncyc: clock_seq()
            if nt is None: break
            _, a, v = writes[wi]; wi += 1
            now = nt * cyc
            if a < 8:
                pu = pulses[a >> 2]; r = a & 3; pu.r[r] = v
                if r == 1: pu.sw_reload = True
                elif r == 2: pu.timer = (pu.timer & 0x700) | v
                elif r == 3:
                    pu.timer = (pu.timer & 0xFF) | (v & 7) << 8
                    if enabled & (1 << (a >> 2)): pu.length = LENGTHS[v >> 3]
                    pu.env.start = True
                    flags['retrig'][a >> 2] = True; flags['hi'][a >> 2] = v
            elif a < 12:
                r = a & 3; tri.r[r] = v
                if r == 2: tri.timer = (tri.timer & 0x700) | v
                elif r == 3:
                    tri.timer = (tri.timer & 0xFF) | (v & 7) << 8
                    if enabled & 4: tri.length = LENGTHS[v >> 3]
                    tri.lin_reload = True
                    flags['retrig'][2] = True; flags['hi'][2] = v
            elif a < 16:
                r = a & 3; noi.r[r] = v
                if r == 3:
                    if enabled & 8: noi.length = LENGTHS[v >> 3]
                    noi.env.start = True
                    flags['retrig'][3] = True; flags['hi'][3] = v
            elif a == 0x10: dmc_rate, dmc_loop = v & 15, bool(v & 0x40)
            elif a == 0x12: dmc_addr = 0xC000 + v * 64
            elif a == 0x13: dmc_len = v * 16 + 1
            elif a == 0x15:
                enabled = v & 0x1F
                for k, c in enumerate((p1, p2, tri, noi)):
                    if not v & (1 << k): c.length = 0
                if v & 0x10:
                    if now >= dmc_until:        # a sample only (re)starts when the last one ended
                        dmc_until = now + (1e18 if dmc_loop else dmc_len * 8 * rates[dmc_rate])
                        flags['dmc'].append((dmc_addr, dmc_len, dmc_rate, dmc_loop))
                else: dmc_until = -1.0
            elif a == 0x17:
                seq_mode5 = bool(v & 0x80); seq_t0 = now; seq_step = 0
                if seq_mode5:
                    for c in (p1, p2, tri, noi): c.quarter(); c.half()
        st = dict(dmc=flags['dmc'])
        st['p'] = [(bool(enabled & (1 << k)) and pu.length > 0 and not pu.muted() and pu.volume() > 0,
                    pu.volume(), pu.timer, pu.r[0] >> 6, flags['retrig'][k], flags['hi'][k])
                   for k, pu in enumerate(pulses)]
        st['t'] = (bool(enabled & 4) and tri.length > 0 and tri.lin > 0 and tri.timer >= 2,
                   15, tri.timer, 0, flags['retrig'][2], flags['hi'][2])
        st['n'] = (bool(enabled & 8) and noi.length > 0 and noi.volume() > 0,
                   noi.volume(), noi.r[2] & 15, noi.r[2] >> 7, flags['retrig'][3], flags['hi'][3])
        frames.append(st)
    return frames, phase, spf

# ------------------------------------------------------------------ notes
STABLE = 4          # frames a new pitch must hold to count as a new (legato) note
def midi_of(hz): return 69 + 12 * math.log2(hz / 440.0)

def channel_notes(frames, ch, clock):
    """Notes of one tonal channel (0, 1 pulses; 2 triangle):
    dict(voice, start, end, pitch=[midi per frame], vol=[0-15], duty=[0-3])."""
    get = (lambda st: st['p'][ch]) if ch < 2 else (lambda st: st['t'])
    div = 32 if ch == 2 else 16
    # drivers that rewrite the period high byte every frame make an unchanged write
    # meaningless; others write it only for new notes, where it restarts the note
    aud = [get(st)[0] for st in frames]
    hiw = sum(1 for st in frames if get(st)[5] is not None and get(st)[0])
    every_frame = hiw > 0.5 * max(1, sum(aud))
    notes, cur = [], None
    prev_hi, prev_vol = None, 0
    for i, st in enumerate(frames):
        a, vol, timer, duty, retrig, hi = get(st)
        p = midi_of(clock / (div * (timer + 1)))
        new = False
        if a:
            if cur is None: new = True
            elif hi is not None and (hi != prev_hi or not every_frame): new = True
            elif ch < 2 and vol >= prev_vol + 3 and vol >= 4: new = True   # re-attack
            else:
                # a new pitch held for STABLE frames is a new note (legato)
                base = round(cur['pitch'][0])
                if round(p) != base and len(cur['pitch']) >= STABLE:
                    ahead = [get(frames[j]) for j in range(i, min(len(frames), i + STABLE))]
                    if len(ahead) == STABLE and all(x[0] and round(midi_of(clock / (div * (x[2] + 1)))) == round(p)
                                                    for x in ahead) \
                            and len(set(round(q) for q in cur['pitch'][-STABLE:])) == 1:
                        new = True
        if hi is not None: prev_hi = hi
        if new:
            if cur: cur['end'] = i; notes.append(cur)
            cur = dict(voice=ch, start=i, end=None, pitch=[], vol=[], duty=[])
        if cur is not None:
            if a:
                cur['pitch'].append(p); cur['vol'].append(vol); cur['duty'].append(duty)
            else:
                cur['end'] = i; notes.append(cur); cur = None
        prev_vol = vol if a else 0
    if cur: cur['end'] = len(frames); notes.append(cur)
    return notes

def noise_notes(frames):
    notes, cur = [], None
    prev_vol = 0
    for i, st in enumerate(frames):
        a, vol, idx, mode, retrig, hi = st['n']
        new = a and (cur is None or hi is not None or vol >= prev_vol + 3)
        if new:
            if cur: cur['end'] = i; notes.append(cur)
            cur = dict(voice=3, start=i, end=None, idx=[], mode=mode, vol=[])
        if cur is not None:
            if a: cur['idx'].append(idx); cur['vol'].append(vol)
            else: cur['end'] = i; notes.append(cur); cur = None
        prev_vol = vol if a else 0
    if cur: cur['end'] = len(frames); notes.append(cur)
    return notes

def dmc_sample(ram, addr, length, rate_idx, pal, fps):
    """Decode a DMC sample: per-frame loudness (0-1) and the zero-crossing rate (Hz)."""
    rates = DMC_PAL if pal else DMC_NTSC
    clock = 1662607 if pal else 1789773
    bits_per_s = clock / rates[rate_idx]
    level, out = 64, []
    for b in ram[addr:addr + length]:
        for k in range(8):
            if b >> k & 1: level = min(127, level + 2)
            else: level = max(0, level - 2)
            out.append(level)
    if not out or not any(ram[addr:addr + length]): return None
    mean = sum(out) / len(out)
    per = max(1, int(bits_per_s / fps))
    env = []
    for k in range(0, len(out), per):
        seg = out[k:k + per]
        env.append(math.sqrt(sum((x - mean) ** 2 for x in seg) / len(seg)))
    peak = max(env) or 1
    zc = sum(1 for x, y in zip(out, out[1:]) if (x - mean) * (y - mean) < 0)
    return [e / peak for e in env], zc / 2 / (len(out) / bits_per_s)

# ------------------------------------------------------------------ patches
UZ_RATE = 15734.0               # Uzebox mixer: one sample per scan line
DUTY_WAVE = {0: 3, 1: 3, 2: 4, 3: 5}       # 12.5% (no Uzebox wave: 25%), 25, 50, 75
DUTY_NAME = {0: 'sq12', 1: 'sq25', 2: 'sq50', 3: 'sq75'}

def fit_envelope(shape, kfps, tol):
    """Uzebox envelope commands [(delta, cmd, param)] (60 Hz kernel frames) reproducing
    a volume curve shape[i] (0-1 at the song's frame rate) within tol (0-255)."""
    n = len(shape)
    if not n: return [(0, 'PC_ENV_VOL', 0), (0, 'PC_ENV_SPEED', 0)]
    m = max(1, int(round(n * 60 / kfps)))
    y = [255 * shape[min(n - 1, int(k * kfps / 60))] for k in range(m)]
    cmds = [(0, 'PC_ENV_VOL', int(round(y[0])))]
    i, v, last_t, speed = 0, round(y[0]), 0, 0
    while i < m - 1:
        best = None
        for j in range(m - 1, i, -1):
            s = max(-128, min(127, int(round((y[j] - v) / (j - i)))))
            ok, w = True, v
            for k in range(i + 1, j + 1):
                w = max(0, min(255, w + s))
                if abs(w - y[k]) > tol: ok = False; break
            if ok: best = (j, s, w); break
        if best is None: best = (i + 1, max(-128, min(127, int(round(y[i + 1] - v)))), None)
        j, s, w = best
        if s != speed:
            cmds.append((i - last_t, 'PC_ENV_SPEED', s)); last_t = i; speed = s
        if w is None: w = max(0, min(255, v + s))
        v, i = w, j
    if speed: cmds.append((m - 1 - last_t, 'PC_ENV_SPEED', 0))
    return cmds

def pitch_cmds(pattern):
    """The pitch part of sid2uze's patches (arpeggio loops, steps) for a pattern."""
    # an instant-attack, full-sustain SID envelope gives exactly WAVE, ENV_VOL, ENV_SPEED
    # before the pitch commands
    cmds = S.patch_commands(('wave', 0, 0x00, 0xF0, pattern))
    assert [c[1] for c in cmds[:3]] == ['PC_WAVE', 'PC_ENV_VOL', 'PC_ENV_SPEED']
    return cmds[3:]

def merge_timeline(env, pitch):
    """Interleave two delta-timed command lists into one."""
    def absolute(lst):
        t, out = 0, []
        for d, c, p in lst: t += d; out.append((t, c, p))
        return out
    # loops in the pitch list must stay contiguous: if it loops, put the envelope first
    if any(c == 'PC_LOOP_START' for d, c, p in pitch):
        return env + pitch
    allc = sorted(absolute(env) + absolute(pitch), key=lambda x: x[0])
    out, t = [], 0
    for at, c, p in allc: out.append((at - t, c, p)); t = at
    return out

# ------------------------------------------------------------------ conversion
def convert(path, out, volume, mute, ram, dmc_drums, verbose=True):
    vgm = read_vgm(path)
    pal = vgm['pal']
    fps = vgm['clock'] / (33247.5 if pal else 29780.5)      # NES frame rate (CPU clock / cycles a frame)
    kfps = 50.0 if pal else 60.0                               # the tracker's ticks a second
    frames, phase, spf = run_apu(vgm, fps)
    F = len(frames)
    rep = []
    tags = vgm['tags']
    title = tags.get('title') or os.path.splitext(os.path.basename(path))[0]
    game = tags.get('game', '')
    rep.append('tune: %s%s (%s, %.1f s, %d frames at %.2f Hz)'
               % (title, ' - ' + game if game else '', 'PAL' if pal else 'NTSC', F / fps, F, fps))
    if vgm['fds']: rep.append('note: FDS expansion sound is not converted')
    for k, n in vgm['other'].items(): rep.append('note: %d writes for %s ignored' % (n, k))
    dac = sum(1 for t, a, v in vgm['writes'] if a == 0x11)
    if dac > 64: rep.append('note: %d direct DMC level writes ($4011, PCM played by the CPU) ignored' % dac)

    # notes
    tonal = channel_notes(frames, 0, vgm['clock']) + channel_notes(frames, 1, vgm['clock']) + \
            channel_notes(frames, 2, vgm['clock'])
    noise = noise_notes(frames)
    dmc = []
    if dmc_drums:
        for i, st in enumerate(frames):
            for (addr, length, rate, loop) in st['dmc']:
                dmc.append(dict(voice=3, start=i, sample=(addr, length, rate), loop=loop))
    # loop: the VGM's own loop point, else search the notes
    loop = None
    if vgm['loop'] is not None:
        ls = int(round((vgm['loop'] - phase) / spf))
        if 0 <= ls < F - 2: loop = (ls, F - ls)
    end = F
    if not loop:
        allnotes = [dict(voice=n['voice'], start=n['start'], note=int(round(n['pitch'][0])), kind='t')
                    for n in tonal] + [dict(voice=3, start=n['start'], note=0, kind='n') for n in noise]
        lp, _ = S.find_any_loop(allnotes, F) if allnotes else (None, 0)
        if lp: loop = lp; end = lp[0] + lp[1]
        else:
            last = max([n['end'] for n in tonal + noise] + [d['start'] + 30 for d in dmc] + [1])
            end = min(F, last + int(S.MAX_TAIL * fps))
    rep.append('loop: %s' % ('from %.2f s, %.2f s long%s' % (loop[0] / fps, loop[1] / fps,
               ' (the VGM loop point)' if vgm['loop'] is not None else ' (found in the notes)') if loop
               else 'none: the song plays once (%.1f s), then restarts' % (end / fps)))

    # instruments
    pats = Counter(); vib = 0
    events = []                          # (start, end, ch, note, vol, key)
    for n in tonal:
        if n['start'] >= end: continue
        ch = n['voice']
        base = int(round(n['pitch'][0]))
        offs = [int(round(p - base)) for p in n['pitch']]
        pattern = S.pitch_pattern(offs)
        pats[pattern[0]] += 1
        if any(abs(p - base - o) > 0.3 for p, o in zip(n['pitch'], offs)): vib += 1
        peak = max(n['vol'])
        shape = tuple(v / peak for v in n['vol'])
        if ch == 2: wave, wname = 2, 'tri'
        else:
            d = Counter(n['duty']).most_common(1)[0][0]
            wave, wname = DUTY_WAVE[d], DUTY_NAME[d]
        events.append(dict(start=n['start'], end=n['end'], ch=ch, note=base, peak=peak,
                           group=('wave', wave, wname, pattern), shape=shape))
    noise_periods = NOISE_PAL if pal else NOISE_NTSC
    def noise_param(idx, mode):
        rate = vgm['clock'] / noise_periods[idx]
        div = max(0, min(127, int(round(UZ_RATE / rate)) - 1))
        return (div << 1) | (0 if mode else 1)      # NES short mode -> Uzebox 7-bit LFSR
    for n in noise:
        if n['start'] >= end: continue
        steps = tuple(noise_param(x, n['mode']) for x in n['idx'][:8])
        while len(steps) > 1 and steps[-1] == steps[-2]: steps = steps[:-1]
        peak = max(n['vol'])
        events.append(dict(start=n['start'], end=n['end'], ch=3, note=60, peak=peak,
                           group=('noise', steps), shape=tuple(v / peak for v in n['vol'])))
    dmc_info = {}
    dropped_noise = 0
    if dmc:
        for dd in dmc:
            key = dd['sample']
            if key not in dmc_info:
                dec = dmc_sample(vgm['dmc_ram'], key[0], key[1], key[2], pal, fps)
                if dec is None:                # no sample data in the VGM: a generic drum
                    dur = max(2, int(key[1] * 8 * (DMC_PAL if pal else DMC_NTSC)[key[2]] / vgm['clock'] * fps))
                    shape = tuple(max(0.0, 1 - k / dur) for k in range(dur))
                    param = noise_param(6 if key[1] < 300 else 12, 0)
                else:
                    shape, zcr = dec
                    shape = tuple(shape)
                    param = max(0, min(127, int(round(UZ_RATE / max(1.0, 2 * zcr))) - 1)) << 1 | 1
                dmc_info[key] = (shape, param)
            shape, param = dmc_info[key]
            events.append(dict(start=dd['start'], end=dd['start'] + len(shape), ch=3, note=60, peak=15,
                               group=('dmc', (param,), key), shape=shape, dmc=True))
        # the noise channel plays one sound: a DMC drum wins over a noise note that starts
        # during its first frames, and cuts one that is still sounding
        hits = sorted(e['start'] for e in events if e.get('dmc'))
        import bisect
        keep = []
        for e in events:
            if e['ch'] == 3 and not e.get('dmc'):
                k = bisect.bisect_right(hits, e['start']) - 1
                if k >= 0 and e['start'] - hits[k] < 6: dropped_noise += 1; continue
            keep.append(e)
        events = keep

    # envelopes: within a group, a shorter note's curve is usually the start of a longer
    # one (the next note cut it off), so shapes are matched as prefixes
    def build_keys(tol_shape, tol_env):
        reps = {}                                   # group -> [representative shapes]
        assign = []
        for e in sorted(events, key=lambda e: -len(e['shape'])):
            lst = reps.setdefault(e['group'], [])
            sh = e['shape']
            hit = None
            for k, r in enumerate(lst):
                L = min(len(r), len(sh))
                if L and max(abs(a - b) for a, b in zip(r[:L], sh[:L])) <= tol_shape + 1.0 / max(1, e['peak']):
                    hit = k; break
            if hit is None: lst.append(sh); hit = len(lst) - 1
            assign.append((e, hit))
        keys = {}
        for e, k in assign:
            g = e['group']
            sh = reps[g][k]
            env = fit_envelope(sh, fps, tol_env)
            if g[0] == 'wave':
                cmds = [(0, 'PC_WAVE', g[1])] + merge_timeline(env, pitch_cmds(g[3]))
                pt = {'static': '', 'arp': ' arp', 'steps': ' steps'}[g[3][0]]
                name = '%s %df%s' % (g[2], len(sh), pt)
            else:
                steps = g[1]
                nc = [(0, 'PC_NOISE_PARAMS', steps[0])] + [(1, 'PC_NOISE_PARAMS', p) for p in steps[1:]]
                cmds = merge_timeline(env, nc) if len(steps) > 1 else nc + env
                name = ('dmc %04X' % g[2][0]) if g[0] == 'dmc' else 'noise %d %df' % (steps[0] >> 1, len(sh))
            key = ('noise' if g[0] != 'wave' else 'wave', name, tuple(cmds))
            keys[id(e)] = key
        return keys
    tol = (0.08, 14)        # envelope error: just under one NES volume step (17)
    while True:
        keys = build_keys(*tol)
        nk = len(set(keys.values()))
        if nk <= S.UZT_MAXINST or tol[0] > 1: break
        tol = (tol[0] * 1.5, tol[1] * 1.5)
    order = []
    for e in sorted(events, key=lambda e: e['start']):
        k = keys[id(e)]
        if k not in order: order.append(k)
    if len(order) > S.UZT_MAXINST:
        raise SystemExit('too many instruments (%d) even after merging similar envelopes' % len(order))
    if tol[0] > 0.08:
        rep.append('instruments: %d; similar envelopes merged to fit 64 patch slots' % len(order))
    else:
        rep.append('instruments: %d' % len(order))
    idx = {k: i for i, k in enumerate(order)}

    # note events for the .uzt writer
    level = {0: 1.0, 1: 1.0, 2: 1.0, 3: 0.9}
    sev, sprog = [], [None] * 4
    by_ch = {}
    for e in events: by_ch.setdefault(e['ch'], []).append(e)
    for ch, lst in by_ch.items():
        lst.sort(key=lambda e: e['start'])
        for a, b in zip(lst, lst[1:]): a['next'] = b['start']
    for e in sorted(events, key=lambda e: (e['start'], e['ch'])):
        ch, p = e['ch'], idx[keys[id(e)]]
        if sprog[ch] != p: sev.append((e['start'], 'pc', ch, p)); sprog[ch] = p
        vel = max(2, min(127, int(round(volume * level[ch] * e['peak'] / 15))))
        sev.append((e['start'], 'on', ch, max(0, min(126, e['note'])), vel))
        stop = min(e['end'], end)
        if e.get('next', end) - stop >= 1 and stop > e['start'] and not e.get('dmc'):
            sev.append((stop, 'on', ch, e['note'], 0))

    S.UZT_MUTE = set(mute)
    S.UZT_MAXPAT = S.UZT_RAM_PATTERNS[ram]
    def patch_bytes(k):
        cmds = list(k[2])
        stored = cmds[:S.UZT_MAXCMDS]
        b = bytearray(128)
        b[0] = 1 if k[0] == 'noise' else 0
        b[1] = len(stored) * 3 + 2
        nm = k[1][:22].encode('ascii', 'replace')
        b[2:2 + len(nm)] = nm
        st = bytearray()
        for d, c, prm in stored: st += bytes((min(255, d), S.PC_CODES[c], prm & 255))
        st += b'\x00\xff'
        b[32:32 + len(st)] = st
        return bytes(b), len(cmds)
    name = title.encode('ascii', 'replace').decode().strip() or 'NES'
    urep = S.write_uzt(out, name, sev, order, loop, end, patch_bytes=patch_bytes,
                       tempo=125 if pal else 150, hz=fps, note_volume=True, note_cuts=True,
                       unit='NES frames')
    counts = Counter(e['ch'] for e in events)
    rep.append('notes: pulse 1 %d, pulse 2 %d, triangle %d, noise %d%s'
               % (counts[0], counts[1], counts[2], counts[3] - len([e for e in events if e.get('dmc')]),
                  ', DMC drums %d (%d samples)' % (len(dmc), len(dmc_info)) if dmc else ''))
    if dropped_noise: rep.append('noise channel: %d noise notes dropped under DMC drums' % dropped_noise)
    rep.append('pitch patterns: %s' % dict(pats))
    if vib: rep.append('notes with vibrato or bends below a semitone: %d - played without them' % vib)
    if dmc: rep.append('DMC samples are played as noise drums shaped like each sample')
    rep += urep
    if verbose: print('\n'.join(rep))
    return rep

def main():
    ap = argparse.ArgumentParser(description='Convert NES (2A03) VGM/VGZ music to a UzeTracker .uzt song.')
    ap.add_argument('vgm')
    ap.add_argument('-o', '--out', help='output .uzt (default: the input name, .uzt)')
    ap.add_argument('--volume', type=int, default=S.UZT_VOLUME,
                    help='tracker volume (1-127) for NES volume 15 (default %d)' % S.UZT_VOLUME)
    ap.add_argument('--mute', default='', help='Uzebox channels to leave empty, e.g. 4 or 1,4')
    ap.add_argument('--ram', choices=('128k', '8m'), default='128k',
                    help='SPI RAM the song must fit: 128k (80 patterns) or 8m (255, UzeTang)')
    ap.add_argument('--no-dmc', action='store_true', help="don't turn DMC samples into noise drums")
    a = ap.parse_args()
    out = a.out or os.path.splitext(a.vgm)[0] + '.uzt'
    mute = [int(x) - 1 for x in a.mute.split(',') if x.strip()]
    if any(not 0 <= m <= 3 for m in mute): ap.error('--mute takes channels 1-4')
    try:
        convert(a.vgm, out, max(1, min(127, a.volume)), mute, a.ram, not a.no_dmc)
    except SystemExit as e:
        print(e); sys.exit(1)
    print('wrote %s' % out)

if __name__ == '__main__':
    main()
