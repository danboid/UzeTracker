# sid2uze

sid2uze converts C64 SID music for the Uzebox. It runs the tune's own player on a 6502
emulator, records every SID register write, and turns that into notes and Uzebox patches:
a UzeTracker song (`.uzt`), a MIDI file plus patch bank, and a kernel stream song.

It needs Python 3 and py65:

    pip install py65

## Converting a sid to a UzeTracker song (--uzt)

    python3 sid2uze.py convert Sanxion.sid --out Sanxion --uzt

Writes `Sanxion.uzt`: the song with its patches, ready to load in UzeTracker (Disk Op,
SONGS). Copy it to the SD card under an 8.3 name, i.e. at most 8 characters before `.uzt`.
It also writes the MIDI, patch, report and stream files described below.

## Converting a track from a multi song sid

To list all of the tracks within a multitrack sid run:

    python3 sid2uze.py list Last_Ninja_2.sid

We want to convert track 1:

    python3 sid2uze.py convert Last_Ninja_2.sid --song 1 --out LN2-1 --uzt

For an Uzebox with 8 MB of SPI RAM, such as the UzeTang, add `--uzt-ram 8m`: the song can
then use 255 patterns instead of 80. Last Ninja 2 track 1 then converts at its natural one
row per frame (117 patterns) instead of 4-frame rows with note delays.

## Files with several songs (sub-tunes)

Many .sid files hold several songs: the title tune, in-game music, jingles. `list` shows
the file's details and, for each song, its timing, note count, voices, drums and length:

    python3 sid2uze.py list bionic.sid

    song timing notes  voices drums length
       1 VBI      989  123    yes   loops: intro 0.92 s, loop 48.00 s
       2 VBI       55  123    yes   plays once, 7.4 s
       ...
       5 VBI     2906  123    yes   loops: intro 0.18 s, loop 237.96 s *62 s checked
       ...
       7 VBI     3246  123    yes   no loop found in 300 s

A * marks a loop found from only part of the repeat (the capture holds the start of the
second time round, not all of it): the rest of the song may differ when it comes round.
Some players never repeat exactly (Last Ninja 2's later passes run at a slightly different
length and transposition), so for those this "first pass" loop is the best there is. A
song that plays once ends --max-tail seconds (default 2) after its last note and restarts
from the top. With no loop found, convert uses the whole capture and restarts from the
top; --loop START,LENGTH sets one by hand. A longer --seconds can find loops after long intros, but list and
convert get much slower (minutes per song at 900 s) and can report loops that aren't real.

--song picks what to convert: one song (--song 3), a list (--song 1,4,7), a range
(--song 2-5) or every song (--song all). The default is the file's start song. With more
than one, each song's files get its number added, e.g. --out bc --song 1-3 writes bc01.mid,
bc01.uzt, bc02.mid, ... (short enough for the 8.3 names UzeTracker needs on the SD card,
if --out is 6 characters or fewer), and --cache FILE becomes FILE01, FILE02, ... The song
number is also added to the tune's name, e.g. "Bionic Commando #3". If one song's .uzt
doesn't fit, its other files and the other songs are still written.

The timing column says how the player is driven:

- VBI: called once a frame (50 Hz).
- CIA: called from CIA 1 timer A, at the rate the tune sets (60 Hz if it sets none). This
  includes multi-speed tunes, which get several calls a frame.
- IRQ: an RSID tune, or a PSID with play address 0. The tune installs its own interrupts
  and runs on a small C64 model (see below).

## RSID tunes

RSID files are tunes that need a real C64: raster or CIA interrupts they set up themselves,
NMI digis, busy loops. sid2uze runs them on a small C64 model:

- the CPU, RAM and the $01 banking of BASIC, KERNAL and I/O;
- CIA 1 timers (IRQ) and CIA 2 timers (NMI), and the VIC raster counter and interrupt;
- the KERNAL interrupt entry and exit code (the rest of the KERNAL is stubbed).

The SID writes are grouped into 50 Hz frames by CPU cycle, so tunes on other interrupt
rates keep their real speed. They convert like any other tune:

    python3 sid2uze.py list RoboCop.sid
    python3 sid2uze.py convert RoboCop.sid --song 2 --out robocop --uzt

Limits:

- Digi samples (played by fast $D418 volume writes) can't be converted; only the notes are.
  `list` marks songs that use them, and songs that are only samples (RoboCop's speech and
  effects, songs 6 and 7).
- Fast multi-speed effects within a frame are reduced to one value per frame.
- RSIDs written in C64 BASIC (BASIC flag set) aren't supported.
- 6502 illegal opcodes aren't emulated; sid2uze warns if a tune uses them.

Emulating every interrupt makes conversion slower than for PSIDs: about 45 s for
5 minutes of a tune with an NMI digi, on a typical PC.

## Notes on UzeTracker conversions

- Timing is frame-exact: tempo 125 makes the tracker tick 50 times a second, once per
  C64 frame, and the speed (ticks per row) is the tune's own step length, found from the
  note starts (Commando: 6). Notes off that grid get an EDx note delay.
- Voices 1-3 go to tracker channels 1-3 and drum hits to channel 4 (noise). The note-offs
  sid2uze writes become OFF cells.
- Instruments become patch slots 00-63 (drums first), named after the SID settings, e.g.
  "sq50 AD0A SR2A arp". Over 64, the least used play on the closest kept patch. The
  tracker plays the first 20 commands of a patch; longer ones are listed in the report.
- The notes become 64-row patterns, and repeated patterns are stored once. The intro before
  the loop point gets its own short pattern(s) with a D00 break, and the song's restart
  position is the loop start, so the song loops like the original.
- Each pattern's first note on a channel carries its instrument and a Cxx volume, so a
  pattern sounds the same wherever it is used in the order list. --uzt-volume N (1-127,
  default 70) sets that volume: at the 100 the MIDI and stream outputs use, four loud SID
  voices clip the Uzebox mixer.
- Limits: 255 song positions, and 80 patterns for an Uzebox with 128 KB of SPI RAM
  (UzeTracker 1.2.4 or later). --uzt-ram 8m allows 255 patterns, for 8 MB of SPI RAM like
  the UzeTang FPGA Uzebox; a song with more than 80 patterns won't load on a 128 KB
  machine, and the report says when a song needs the bigger RAM.
- If a tune needs more patterns or positions than that, sid2uze tries 32- and 16-row
  patterns, then longer rows with EDx delays for the notes in between (timing stays exact;
  a few notes that would share a row with another on the same channel are dropped, at
  most 1%). If nothing fits, the .uzt is skipped with a warning saying how many seconds
  would fit; the other files are still written. Shorten it with --seconds or --loop.
- --uzt-mute CHANNELS leaves tracker channels empty in the .uzt, e.g. --uzt-mute 4 for no
  drums (channel 4, noise), or --uzt-mute 1,4. Channels 1-3 are SID voices 1-3. Patches
  only a muted channel used get no slot, so the others move down; the MIDI, patch and
  stream files are not affected.
- Drum flams, two drum hits up to 2 frames apart (often two SID voices), become one hit,
  the later one: one noise channel can't play both, and that is what the MIDI and stream
  outputs sound like too.

## MIDI, patch and stream outputs

    python3 sid2uze.py convert tune.sid --out tune             # PSID file
    python3 sid2uze.py convert --ram dump.bin --init AE00,AE09 --play AE0C --out tune
    python3 sid2uze.py analyse ...        # activity / size report only
    python3 sid2uze.py dump ... --out regs.txt

`convert` always writes:

| File | |
|---|---|
| `tune.mid` | The notes, for the Uzebox `midiconv` tool (see below) |
| `tune_patches.inc` | The patches, in the usual Uzebox `.inc` layout (also loads in UzeTracker) |
| `tune_report.txt` | What was found: loop, notes per voice, instruments, approximations |
| `tune_stream.bin`, `tune_stream.h` | The song in the kernel's `MUSIC_ENGINE=STREAM` format (as IK748 plays it from SPI RAM); the `.h` gives its length, loop offset and patch table entries |

`--ram` takes a raw 64 KB C64 RAM dump instead of a .sid, with the player's init address(es)
and play address, for game music that isn't packaged as a .sid.

Then convert the MIDI with the Uzebox midiconv tool:

    midiconv -f 72 -1 -2 -3 tune.mid tune_song.inc

The MIDI file uses 50 ticks per quarter note at 60 BPM (one tick per C64 frame), so -f 72
gives Uzebox 60 Hz frames and the tune plays at the original speed. -1 -2 -3 keep the
note-offs sid2uze writes on the three tonal channels: it only writes one where a voice
falls silent before its next note (--gap, default 4 frames), since back-to-back notes
retrigger the channel anyway. This keeps rests correct at a fraction of the size of full
note-offs. Loop markers S/E are written when a loop is found. Audition tune_patches.inc in
UzeSynth or with uzerender.

## Options

| Option | |
|---|---|
| `--song SONGS` | Sub-tune(s): `3`, `1,4,7`, `2-5` or `all` (default: the file's start song) |
| `--seconds S` | How much of the tune to capture (default 300) |
| `--loop START,LENGTH` | Set the loop by hand, in seconds |
| `--out NAME` | Output name |
| `--cache FILE` | Keep the captured register log, so reruns skip the 6502 emulation |
| `--max-tail S` | Trim silence before the loop point to at most S seconds (default 2), so tunes that end with a long fade or pause restart promptly |
| `--gap N` | Write a note-off only before a rest of at least N frames (default 4) |
| `--uzt` | Also write `NAME.uzt` for UzeTracker |
| `--uzt-volume N` | Note volume in the .uzt, 1-127 (default 70) |
| `--uzt-mute CHANNELS` | Leave tracker channels (1-4, e.g. `4` or `1,4`) empty in the .uzt |
| `--uzt-ram 128k` / `8m` | SPI RAM of the Uzebox the .uzt is for: 80 or 255 patterns (default 128k) |
| `--ram FILE --init A[,B] --play C` | Use a C64 RAM dump instead of a .sid (hex addresses) |

## How it converts

- Notes come from the gate bit (a gate cleared and set again in one frame retriggers);
  base pitch from the SID frequency register (PAL clock).
- Per note, the per-frame semitone offsets are classified: a repeating cycle becomes a
  looping arpeggio patch (PC_LOOP_START/END with NOTE_UP/DOWN steps), a one-way run
  becomes pitch steps (slides, drum drops), anything else plays static.
- Triangle -> wave 2, sawtooth -> wave 1, pulse -> the nearest of the 25/50/75% squares,
  ring-modulated triangle -> wave 6 (approximation), mostly-noise notes -> the noise
  channel as drums (MIDI channel 10; note n = patch n, drum patches come first).
- SID attack/decay/sustain map to the patch's start volume and envelope speeds using
  the SID's timing tables; similar envelopes are merged.
- Not reproduced (reported): filters, vibrato and sub-semitone bends, pulse-width
  sweeps, hard sync, exact ring modulation, digi samples.

GPL-3.0-or-later.
