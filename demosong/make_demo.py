#!/usr/bin/env python3
"""
UzeTracker demo song "Orbit Seven" - an original early-60s space-age style
instrumental (organ-like tremolo lead, twang/echo guitar, bass, drums).

Writes:
  ORBIT.MID    - MIDI file, Uzebox layout: MIDI channels 1-4 = tracker channels
                 1-4; channel 4 is the noise channel where the note number is the
                 patch number (kernel convention)
  PATCHES.INC  - the patch bank (default UzeTracker patches)

Timing: 4 rows per quarter note in UzeTracker, so a 16th note = 1 row.
"""
import struct

BPM = 128
DIV = 96               # MIDI ticks per quarter note
S = DIV // 4           # ticks per 16th (one tracker row)
BAR = 16               # 16ths per bar

# ---------------------------------------------------------------- patches
# (name, type, [(wait, cmd, param), ...])   type 0 = wave, 1 = noise
# PC_NOTE_HOLD stops the patch from the next frame until the note is released, so the
# release after it needs a wait of 1: with 0 it runs straight away, in the same frame.
PATCHES = [
    ("Sky Lead (tremolo)", 0, [(0,"PC_WAVE",9),(0,"PC_ENV_VOL",150),(0,"PC_TREMOLO_LEVEL",56),
                               (0,"PC_TREMOLO_RATE",28),(1,"PC_NOTE_HOLD",0),(1,"PC_ENV_SPEED",-10)]),
    ("Twang Guitar", 0,        [(0,"PC_WAVE",1),(0,"PC_ENV_VOL",150),(0,"PC_ENV_SPEED",-16)]),
    ("Echo Guitar", 0,         [(0,"PC_WAVE",7),(0,"PC_ENV_VOL",120),(0,"PC_ENV_SPEED",-24),
                                (3,"PC_ENV_VOL",70),(0,"PC_ENV_SPEED",-12),(4,"PC_ENV_VOL",40),(0,"PC_ENV_SPEED",-6)]),
    ("Space Bass", 0,          [(0,"PC_WAVE",2),(0,"PC_ENV_VOL",190),(0,"PC_ENV_SPEED",-5)]),
    ("Organ Pad", 0,           [(0,"PC_WAVE",6),(0,"PC_ENV_VOL",40),(0,"PC_ENV_SPEED",12),
                                (10,"PC_ENV_SPEED",0),(0,"PC_ENV_VOL",110),(0,"PC_NOTE_HOLD",0),(1,"PC_ENV_SPEED",-8)]),
    ("Kick", 1,                [(0,"PC_NOISE_PARAMS",8),(0,"PC_ENV_VOL",150),(0,"PC_ENV_SPEED",-40),
                                (1,"PC_NOISE_PARAMS",11),(1,"PC_NOISE_PARAMS",14),(3,"PC_NOTE_CUT",0)]),
    ("Snare", 1,               [(0,"PC_NOISE_PARAMS",5),(0,"PC_ENV_VOL",130),(0,"PC_ENV_SPEED",-22),
                                (2,"PC_NOISE_PARAMS",1)]),
    ("Closed Hat", 1,          [(0,"PC_NOISE_PARAMS",1),(0,"PC_ENV_VOL",80),(0,"PC_ENV_SPEED",-40),(5,"PC_NOTE_CUT",0)]),
    ("Crash", 1,               [(0,"PC_NOISE_PARAMS",0),(0,"PC_ENV_VOL",120),(0,"PC_ENV_SPEED",-12),
                                (2,"PC_ENV_SPEED",-3),(0,"PC_NOISE_PARAMS",1)]),
    ("Space Whoosh", 1,        [(0,"PC_NOISE_PARAMS",1),(0,"PC_ENV_VOL",0),(0,"PC_ENV_SPEED",3),
                                (40,"PC_NOISE_PARAMS",2),(30,"PC_NOISE_PARAMS",3),(10,"PC_ENV_SPEED",-2),
                                (30,"PC_NOISE_PARAMS",5),(30,"PC_NOISE_PARAMS",8)]),
    # general purpose extras
    ("Piano", 0,               [(0,"PC_WAVE",8),(0,"PC_ENV_VOL",240),(0,"PC_ENV_SPEED",-7)]),
    ("Soft Strings", 0,        [(0,"PC_WAVE",0),(0,"PC_ENV_VOL",30),(0,"PC_ENV_SPEED",8),(18,"PC_ENV_SPEED",0),
                                (0,"PC_TREMOLO_LEVEL",24),(0,"PC_TREMOLO_RATE",20),(0,"PC_NOTE_HOLD",0),(1,"PC_ENV_SPEED",-6)]),
    ("Square Lead", 0,         [(0,"PC_WAVE",4),(0,"PC_ENV_VOL",200),(0,"PC_NOTE_HOLD",0),(1,"PC_ENV_SPEED",-12)]),
    ("Pluck Bass", 0,          [(0,"PC_WAVE",3),(0,"PC_ENV_VOL",255),(0,"PC_ENV_SPEED",-14)]),
    ("Bell", 0,                [(0,"PC_WAVE",0),(0,"PC_ENV_VOL",255),(0,"PC_ENV_SPEED",-4),(1,"PC_NOTE_UP",12),
                                (1,"PC_NOTE_DOWN",12)]),
    ("Laser FX", 0,            [(0,"PC_WAVE",5),(0,"PC_ENV_VOL",220),(0,"PC_ENV_SPEED",-10),(0,"PC_SLIDE_SPEED",16),
                                (0,"PC_SLIDE",-24),(14,"PC_NOTE_CUT",0)]),
]
LEAD, TWANG, ECHO, BASS, PAD = 0, 1, 2, 3, 4
KICK, SNARE, HAT, CRASH, WHOOSH = 5, 6, 7, 8, 9

LEVEL = 0.7    # overall level: four loud channels must not clip the mixer

def write_patches(path):
    o = ["/*", " * UzeTracker default patches (demo song \"Orbit Seven\" + general purpose)",
         " * Use with: InitMusicPlayer(patches);", " */", ""]
    for i,(name,typ,cmds) in enumerate(PATCHES):
        o.append("//" + name)
        o.append("const char patch%02d[] PROGMEM ={" % i)
        for w,c,p in cmds:
            if c=="PC_ENV_VOL": p=int(round(p*LEVEL))
            o.append("%d,%s,%d," % (w,c,p))
        o.append("0,PATCH_END"); o.append("};"); o.append("")
    o.append("const struct PatchStruct patches[] PROGMEM = {")
    for i,(name,typ,cmds) in enumerate(PATCHES):
        o.append("{%d,0,patch%02d,0,0}%s" % (typ,i,"," if i<len(PATCHES)-1 else ""))
    o.append("};")
    open(path,"w",newline="\r\n").write("\n".join(o)+"\n")

# ---------------------------------------------------------------- notes
NAMES = {"C":0,"C#":1,"Db":1,"D":2,"D#":3,"Eb":3,"E":4,"F":5,"F#":6,"Gb":6,"G":7,"G#":8,"Ab":8,"A":9,"A#":10,"Bb":10,"B":11}
def n(s):
    """'C5' -> MIDI note (C4 = 60)."""
    name, octv = s[:-1], int(s[-1])
    return NAMES[name] + (octv+1)*12

class Track:
    def __init__(self, ch): self.ch, self.ev = ch, []
    def note(self, t16, note, len16, vel=127, prog=None, off=True):
        t = t16*S
        if prog is not None: self.ev.append((t, 0, bytes([0xC0|self.ch, prog])))
        self.ev.append((t, 2, bytes([0x90|self.ch, note, vel])))
        if off: self.ev.append((t+len16*S, 1, bytes([0x80|self.ch, note, 0])))

def melody(tr, t16, seq, transpose=0, prog=None, vel=127):
    """seq: list of (note-name or None for rest, length in 16ths)."""
    first = True
    for nm,ln in seq:
        if nm: tr.note(t16, n(nm)+transpose, ln, vel, prog if first else None); first=False
        t16 += ln
    return t16

# chords: root note name (octave 2 for bass), quality
def chord_tones(root, q):
    r = n(root)
    return {"M":[r,r+4,r+7], "m":[r,r+3,r+7], "7":[r,r+4,r+7,r+10]}[q]

# ---------------------------------------------------------------- song
lead, gtr, bass, drm = Track(0), Track(1), Track(2), Track(3)

VERSE_CH = [("C2","M"),("A1","m"),("F1","M"),("G1","M"),("C2","M"),("A1","m"),("D2","m"),("C2","M")]
VERSE_CH_LAST = ("G1","M")   # bar 7 second half
BRIDGE_CH = [("A1","m"),("E2","m"),("F1","M"),("C2","M"),("D2","m"),("G1","M"),("E2","7"),("E2","7")]

VERSE_A = [  # 8 bars, C major
    ("E5",4),("G5",4),("C6",6),("B5",2),
    ("A5",8),("E5",4),("C5",4),
    ("F5",4),("A5",4),("C6",4),("A5",4),
    ("G5",12),("D5",4),
    ("E5",4),("G5",4),("C6",4),("E6",4),
    ("D6",6),("C6",2),("A5",8),
    ("F5",4),("A5",4),("B5",4),("D6",4),
    ("C6",16),
]
VERSE_B = VERSE_A[:15] + [   # same first half, new answer
    ("G5",4),("C6",4),("E6",6),("D6",2),
    ("C6",4),("A5",4),("E5",8),
    ("F5",2),("G5",2),("A5",4),("G5",4),("B5",4),
    ("C6",12),(None,4),
]
BRIDGE = [
    ("A4",4),("C5",4),("E5",8),
    ("G5",4),("E5",4),("B4",8),
    ("C5",4),("F5",4),("A5",8),
    ("G5",6),("E5",2),("C5",8),
    ("D5",4),("F5",4),("A5",4),("D6",4),
    ("B5",8),("G5",8),
    ("G#5",4),("B5",4),("D6",4),("E6",4),
    ("E6",12),(None,4),
]

def bass_bar(t16, root, q, nxt_root=None, transpose=0):
    r = n(root)+transpose
    fifth = r+7
    seq = [(r,4),(fifth,4),(r+12,4)]
    appr = (n(nxt_root)+transpose-1) if nxt_root else fifth
    seq.append((appr,4))
    for note,ln in seq:
        bass.note(t16, note, ln-1); t16 += ln

def guitar_bar(t16, root, q, transpose=0, patch=ECHO, prog_first=False):
    tones = [x+12+transpose for x in chord_tones(root,q)]   # octave 3
    pat = [tones[0], tones[1], tones[2], tones[1]+12 if len(tones)<4 else tones[3], tones[2], tones[1], tones[0]+12, tones[2]]
    for i,note in enumerate(pat):
        gtr.note(t16+i*2, note, 2, 100, patch if (prog_first and i==0) else None)

def drums_bar(t16, fill=False, crash=False, hats_only=False):
    for r in range(0,16,2):
        if hats_only: p = HAT
        elif r in (0,8): p = KICK
        elif r in (4,12): p = SNARE
        else: p = HAT
        if r==0 and crash: p = CRASH
        if fill and r>=12:
            continue
        drm.note(t16+r, p, 1, 90 if p==HAT else 127, off=False)
    if fill:
        for r in (12,13,14,15): drm.note(t16+r, SNARE, 1, 100+r*2, off=False)

t = 0
# --- intro (4 bars): whoosh, pad swell on C, bass enters, drum fill
drm.note(t, WHOOSH, 32, off=False)
gtr.note(t, n("E4"), 32, 110, PAD)
gtr.note(t+32, n("G4"), 30, 110)
bass.note(t+32, n("C2"), 8, prog=BASS); bass.note(t+40, n("G1"), 8)
bass.note(t+48, n("C2"), 4); bass.note(t+52, n("D2"), 4); bass.note(t+56, n("E2"), 4); bass.note(t+60, n("B1"), 4)
drums_bar(t+32, hats_only=True)
drums_bar(t+48, fill=True)
t += 4*BAR

def verse2(t, mel, transpose=0, first=False):
    melody(lead, t, mel, transpose, LEAD if first else None)
    for b,(root,q) in enumerate(VERSE_CH):
        bt = t+b*BAR
        if b==6:
            r1 = n("D2")+transpose; r2 = n("G1")+transpose
            for k,(note,ln) in enumerate(((r1,4),(r1+7,4),(r2,4),(r2+7,4))):
                bass.note(bt+k*4, note, ln-1)
            guitar_bar(bt, "D2", "m", transpose)
        else:
            nxt = VERSE_CH[b+1][0] if b+1<8 else "C2"
            bass_bar(bt, root, q, nxt, transpose)
            guitar_bar(bt, root, q, transpose, ECHO, first and b==0)
        drums_bar(bt, fill=(b==7), crash=(b==0))
    return t+8*BAR

t = verse2(t, VERSE_A, 0, first=True)
t = verse2(t, VERSE_B, 0)
# --- bridge (8 bars, A minor colour): pad holds chord thirds, bass halves
melody(lead, t, BRIDGE)
for b,(root,q) in enumerate(BRIDGE_CH):
    bt = t+b*BAR
    tones = chord_tones(root,q)
    gtr.note(bt, tones[1]+24, 15, 100, PAD if b==0 else None)
    r = n(root)
    bass.note(bt, r, 7); bass.note(bt+8, r+7 if q!="7" else r+10, 7)
    drums_bar(bt, fill=(b==7), crash=(b==0))
t += 8*BAR
# --- key change up a tone: verse in D major (guitar back to echo)
gtr.ev.append((t*S, 0, bytes([0xC1, ECHO])))
t = verse2(t, VERSE_B, 2)
# --- outro (4 bars): D major, long lead notes, final crash
lead.note(t, n("D6"), 24); lead.note(t+24, n("A5"), 8)
lead.note(t+32, n("F#5"), 8); lead.note(t+40, n("A5"), 8)
lead.note(t+48, n("D6"), 15)
for b in range(4):
    bt = t+b*BAR
    if b<3:
        bass_bar(bt, "D2", "M", None)
        guitar_bar(bt, "D2", "M")
        drums_bar(bt, fill=(b==2), crash=(b==0))
    else:
        bass.note(bt, n("D2"), 15)
        gtr.note(bt, n("F#4"), 15, 100)
        drm.note(bt, CRASH, 1, off=False)
t += 4*BAR
END = t

# ---------------------------------------------------------------- MIDI out
def var(v):
    out=[v&0x7f]; v>>=7
    while v: out.insert(0,(v&0x7f)|0x80); v>>=7
    return bytes(out)

def chunk(evs):
    evs = sorted(evs, key=lambda e:(e[0], e[1]))   # offs before program changes before ons
    d=b""; last=0
    for tm,_,b in evs:
        d += var(tm-last)+b; last=tm
    d += var(0)+b"\xff\x2f\x00"
    return b"MTrk"+struct.pack(">I",len(d))+d

def write_midi(path):
    us = round(60000000/BPM)
    meta = [(0,0,b"\xff\x03"+bytes([11])+b"Orbit Seven"),
            (0,0,b"\xff\x51\x03"+us.to_bytes(3,"big")),
            (END*S,0,b"\xff\x01\x00")]
    trks = [chunk(meta)] + [chunk(tr.ev) for tr in (lead,gtr,bass,drm)]
    open(path,"wb").write(b"MThd"+struct.pack(">IHHH",6,1,len(trks),DIV)+b"".join(trks))

if __name__=="__main__":
    write_patches("PATCHES.INC")
    write_midi("ORBIT.MID")
    print("bars", END//BAR, "rows", END, "patterns", (END+63)//64, "seconds %.1f" % (END/4*60/BPM))
