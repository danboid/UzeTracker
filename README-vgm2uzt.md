# vgm2uzt

vgm2uzt converts NES music, logged as a VGM or VGZ file, into a UzeTracker song (`.uzt`).
VGM files of NES games are on [vgmrips](https://vgmrips.net) (look for packs whose chip is
the NES APU).

It needs Python 3 and `sid2uze.py` in the same folder (it uses sid2uze's `.uzt` writer).
It needs no other packages.

    python3 vgm2uzt.py "05 African Mines.vgz" -o MINES.UZT

Writes `MINES.UZT`, ready to load in UzeTracker (Disk Op, SONGS). Copy it to the SD card
under an 8.3 name, i.e. at most 8 characters before `.uzt`. Without `-o`, the output is the
input's name with `.uzt`.

## Options

| Option | Effect |
|---|---|
| `-o FILE` | the `.uzt` to write |
| `--volume N` | tracker note volume (1-127) for NES volume 15; quieter NES notes scale down from it (default 70) |
| `--mute 4` | leave Uzebox channels empty, e.g. `4` or `1,4` |
| `--ram 8m` | allow 255 patterns, for an Uzebox with 8 MB of SPI RAM such as the UzeTang (default `128k`: 80 patterns) |
| `--no-dmc` | don't turn DMC samples into noise drums |

## How it converts

The NES and the Uzebox are a close match: both have two pulse-like channels, a triangle
and a noise channel.

| NES | Uzebox / UzeTracker |
|---|---|
| pulse 1 | channel 1 |
| pulse 2 | channel 2 |
| triangle | channel 3 (triangle wave) |
| noise | channel 4 (noise) |
| DMC samples | channel 4, as noise drums |

vgm2uzt plays the VGM's register writes through a model of the 2A03's sound hardware:
frame sequencer, volume envelopes, length counters, sweep units, the triangle's linear
counter and DMC sample starts. It reads each channel's state once per NES frame, and
splits it into notes:

- **Instruments.** Each note's volume curve, duty cycle, arpeggio or pitch steps become a
  UzeTracker patch. Notes whose curves match share a patch. A shorter note's curve counts
  as matching when it is the start of a longer one, because the next note cut it off.
  Volume envelopes are rebuilt from `PC_ENV_VOL` and `PC_ENV_SPEED` ramps, within less than
  one NES volume step.
- **Duty cycles.** 25%, 50% and 75% use the matching Uzebox square waves. 12.5% has no
  Uzebox wave and plays as 25%.
- **Volume.** Each note gets its own volume (`Cxx`) from its loudest NES volume, so one patch
  serves a part played at several levels.
- **Noise.** The NES noise period sets the Uzebox noise divider, and the NES short
  ("metallic") mode uses the Uzebox's 7-bit noise. A drum whose period changes over its
  first frames gets those changes in its patch.
- **DMC samples** become noise hits shaped like each sample: the patch follows the sample's
  loudness, and the noise rate follows how fast the sample's waveform crosses zero. A DMC
  hit wins over a NES noise note starting under it, as there is one noise channel.
- **Timing.** The song plays one tick per NES frame (tempo 150, 60 ticks a second; 125 for
  PAL tunes). Speed is the longest row length that keeps every note on time. Notes off that
  grid get an `EDx` note delay.
- **Note-offs** are written as `OFF` with `EC0`, because the Uzebox kernel ignores a plain
  note-off while a patch's envelope is still changing. One that falls inside a row is cut
  there with `ECx`.
- **Loop.** The VGM's loop point becomes the song's restart position. A VGM without one is
  searched for a repeat, or plays once and restarts.

## Limits

- Vibrato and pitch bends smaller than a semitone are left out. The report counts them.
- DMC samples are approximated by noise. Music played by writing the DMC level directly
  (`$4011`, e.g. Super Mario Bros.' timpani) can't be converted.
- The FDS, VRC6, VRC7, MMC5, Namco 163 and Sunsoft 5B expansion chips aren't converted.
- Each pattern cell has one effect. When a note needs both a delay and a volume change,
  a large volume change wins and the note plays on its row start instead. A note shorter
  than a row whose cell already has an effect ends on the next row.
- Songs with more than 64 different instruments have similar envelopes merged.

The report printed after each conversion lists what was approximated.
