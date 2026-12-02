# sid2uze

## Converting a sid to a UzeTracker song (--uzt)

    python3 sid2uze.py convert Sanxion.sid --out Sanxion --uzt

Writes tune.uzt: the song with its patches, ready to load in UzeTracker (Disk Op,
SONGS). Copy it to the SD card under an 8.3 name.

## Converting a track from a multi song sid

To list all of the tracks within a multitrack sid run:

    python3 sid2uze.py list Last_Ninja_2.sid --seconds 900


We want to convert track 1:

    python3 sid2uze.py convert Last_Ninja_2.sid --song 1 --out LN2-1 --uzt

## Notes on UzeTracker conversions

- Timing is frame-exact: tempo 125 makes the tracker tick 50 times a second, once per
  C64 frame, and the speed (ticks per row) is the tune's own step length, found from the
  note starts (Commando: 6). Notes off that grid get an EDx note delay.
- Voices 1-3 go to tracker channels 1-3 and drum hits to channel 4 (noise). The note-offs
  sid2uze writes become OFF cells.
- Instruments become patch slots 00-63 (drums first), named after the SID settings, e.g.
  "sq50 AD0A SR2A arp". Over 64, the least used play on the closest kept patch.
- The notes become 64-row patterns, and repeated patterns are stored once. The intro before
  the loop point gets its own short pattern(s) with a D00 break, and the song's restart
  position is the loop start, so the song loops like the original.
- Each pattern's first note on a channel carries its instrument and a Cxx volume, so a
  pattern sounds the same wherever it is used in the order list. --uzt-volume N (1-127,
  default 70) sets that volume: at the 100 the MIDI and stream outputs use, four loud SID
  voices clip the Uzebox mixer.
- Limits: 255 positions, and 80 patterns for a Uzebox with 128 KB of SPI RAM (UzeTracker
  1.2.4+). --uzt-ram 8m allows 255 patterns, for 8 MB of SPI RAM like the UzeTang FPGA
  Uzebox; such a song won't load on a 128 KB machine. Last Ninja 2 song 1 needs that: at
  its natural one frame per row, its 300 s are 117 patterns. If a tune needs more than the
  limit, sid2uze tries 32- and 16-row patterns, then longer rows with EDx delays for the notes in between (timing stays
  exact; a few notes that would share a row with another on the same channel are dropped,
  at most 1%). If nothing fits, the .uzt is skipped with a warning saying how many seconds
  would fit; the other files are still written. Shorten it with --seconds or --loop.
- Drum flams, two drum hits up to 2 frames apart (often two SID voices), become one hit,
  the later one: one noise channel can't play both, and that is what the MIDI and stream
  outputs sound like too.

## Convert C64 SID music to a MIDI file and a Uzebox patch file.

    pip install py65
    python3 sid2uze.py convert tune.sid --out tune             # PSID file
    python3 sid2uze.py convert --ram dump.bin --init AE00,AE09 --play AE0C --out tune
    python3 sid2uze.py analyse ...        # activity / size report only
    python3 sid2uze.py dump ... --out regs.txt

Writes tune.mid, tune_patches.inc and tune_report.txt. Use --seconds to set the capture
length (long enough for the start of the tune to come round again; --loop START,LENGTH
in seconds forces it) and --cache FILE to keep
the captured register log, so reruns skip the slow 6502 emulation.

--max-tail SECONDS (default 2) trims silence before the loop point, so tunes that end with
a long fade or pause restart promptly. --gap N (default 4) writes a note-off only before a
rest of at least N frames.

Then convert the MIDI with the Uzebox midiconv tool:

    midiconv -f 72 -1 -2 -3 tune.mid tune_song.inc

The MIDI file uses 50 ticks per quarter note at 60 BPM (one tick per C64 frame), so -f 72
gives Uzebox 60 Hz frames and the tune plays at the original speed. -1 -2 -3 keep the
note-offs sid2uze writes on the three tonal channels: it only writes one where a voice falls
silent before its next note (--gap, default 4 frames), since back-to-back notes retrigger
the channel anyway. This keeps rests correct at a fraction of the size of full note-offs. Loop markers S/E are written when
a loop is found. Audition tune_patches.inc in UzeSynth or with uzerender.

## Files with several songs (sub-tunes)

Many .sid files hold several songs: the title tune, in-game music, jingles. List them:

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
length and transposition), so for those this "first pass" loop is the best there is. With
no loop, convert uses the whole capture and restarts from the top; --loop START,LENGTH
sets one by hand. A longer --seconds can find loops after long intros, but list and
convert get much slower (minutes per song at 900 s).

--song picks what to convert: one song (--song 3), a list (--song 1,4,7), a range
(--song 2-5) or every song (--song all). The default is the file's start song. With more
than one, each song's files get its number added, e.g. --out bc --song 1-3 writes bc01.mid,
bc01.uzt, bc02.mid, ... (short enough for the 8.3 names UzeTracker needs on the SD card),
and --cache FILE becomes FILE01, FILE02, ... The song number is also added to the tune's
name, e.g. "Bionic Commando #3".

The timing column is VBI for players called once a frame, which is how sid2uze runs them,
or CIA for players driven by a timer: those may convert at the wrong speed.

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
  sweeps, hard sync, exact ring modulation. RSID tunes and tunes with play address 0
  are not supported yet.

GPL-3.0-or-later.
