# UzeTracker

A native ProTracker 2.3 style music tracker that runs **on the Uzebox** and makes
music for Uzebox games with the Uzebox sound engine. It edits the same patches games
use (`patches.inc`) and exports songs in the kernel's own music format, so a game
plays them with the stock kernel:

```c
InitMusicPlayer(patches);   // patches .inc saved by UzeTracker
StartSong(song_mysong);     // song .inc exported by UzeTracker
```

UzeTracker includes `sid2uze.py`, a Python tool that converts C64 `.sid` music to UzeTracker
`.uzt` songs (and to MIDI files and Uzebox patch banks).

The Uzebox sound engine is missing a few features and filters of the SID so don't expect
perfect conversions, especially if the tracks are quite complex. See README-sid2uze.md for
more information and example commands.

<img src="UzeTracker.png" alt="UzeTracker v1.2" />

If you would prefer to compose for the Uzebox using your favourite sequencer or DAW,
check out the [UzeSynth plugins](https://github.com/danboid/UzeSynth-DPF).

## Hardware

| Needed | Why |
|---|---|
| **128K SPI RAM** (or more) | Song data: 80 patterns x 64 rows x 4 channels (255 patterns with more SPI RAM, e.g. UzeTang's 8 MB), 255 song positions, 64 patches, clipboards, export buffer |
| **SD card, FAT16 format** | Songs, MIDI import, patch banks loading and exporting |
| PS/2 keyboard + [Uzebox keyboard interface](https://uzebox.org/wiki/Uzebox_Keyboard_Interface), **controller port 2** | All editing, and the music keyboard |
| [SNES mouse](https://uzebox.org/wiki/Uzebox_Mouse) **or joypad**, **controller port 1** (optional) | Pointer: click buttons, values, pattern cells, patch list and files |
| [MIDI IN via the UART](https://uzebox.org/wiki/UART#UART_MIDI) (optional) | Play patches and record from a MIDI keyboard |

Video is mode 80 (80x25 text) using UzeboxPC's mode 80 variant, whose inverse glyphs
show the cursor, buttons and selections.

### Does it fit in 4KB?

The program does: 3,092 bytes of static RAM (2,000 of them are the 80x25 screen),
which leaves about 1KB for the stack. The **song** does not. One 64-row pattern is
1KB, so without SPI RAM there would be room for less than one pattern, so SPI RAM is
required. Patches live in SPI RAM too. That needs a small kernel change, described below.

### SPI RAM size

One build works with any amount of SPI RAM. At start-up the tracker asks the kernel
(`SpiRamInitGetSize()`) how much there is, and the title bar shows how many patterns that
gives, e.g. `UZETRACKER 1.2.8  080 PATTERNS`:

| SPI RAM | Patterns | Song positions |
|---|---|---|
| 128 KB (stock Uzebox) | 80 | 255 |
| 512 KB | 255 | 255 |
| 8 MB (UzeTang) | 255 | 255 |

Pattern and position numbers are one byte each (in the tracker and in `.UZT` files), so 255
is the most either can be, even with 8 MB. The first 128 KB is laid out the same either way:

| Address | Size | |
|---|---|---|
| 0x00000 | 16 KB | song header, positions, 64 patches, undo, clipboards, Disk Op file list |
| 0x04000 | 80 KB | patterns 0-79 |
| 0x18000 | 4 KB | export loop table |
| 0x19000 | 28 KB | scratch: building an export, parsing `.inc` files, loading a song header |
| 0x20000 | 175 KB | patterns 80-254, when the SPI RAM is bigger than 128 KB |

A song with more patterns than the machine holds won't load ("SONG NEEDS MORE SPI RAM"),
and the song in memory is kept. Saving and loading take about 0.2 s per pattern.

## Screen

```
 UZETRACKER 1.2.8  080 PATTERNS
 POS / PATT / LEN / SPEED / TEMPO  -+     PLAY  STOP  EDIT        | PATCH nn -+   TYPE
                                          PATTERN RECORD DISK OP  | name
                                          PATCH ED POS +/- UNDO   | CMDS  SONG
 OCTAVE -+  STEP -+  REST                                         | MULTI  KEYOFF REC
 MOUSE KBD SD MIDI indicators                                     | STATUS
 | CH1 WAVE | CH2 WAVE | CH3 WAVE | CH4 NOISE |  patch list
   15 visible rows, the current row in the middle (as in ProTracker)
```

`REST` is the restart position: where the song continues after its last position.
Each cell is `note patch effect`, e.g. `C-4 03 C20`. Notes use MIDI octaves (C-4 = 60).
`OFF` is a key release (note-off).

## Keys (ProTracker 2.3)

**Music keyboard**: the two ProTracker rows play the current patch. While the key is
held the note holds (patches with `PC_NOTE_HOLD` sustain), and releasing the key
releases the note.

* `Z S X D C V G B H N J M , L . ; /` lower octave, `Q 2 W 3 E R 5 T 6 Y 7 U I 9 O 0 P [ = ]` upper octave
* `1` or `` ` `` writes an `OFF` (key release) note
* With **EDIT** on, notes are written at the cursor and the cursor moves by the edit step
* In **RECORD** mode (Right Shift) notes are recorded into the playing pattern,
  rounded to the nearest row. With `KEYOFF REC` on (Alt+O) key releases are recorded as `OFF`
* `MULTI` (Ctrl+M): chords spread over channels 1 to 3

| Key | Action |
|---|---|
| Space | Stop / toggle edit mode |
| Right Alt | Play song |
| Right Ctrl | Play pattern |
| Right Shift | Record (play pattern + edit) |
| F1 / F2 | Octave down / up |
| Up/Down, PgUp/PgDn, Home/End | Move (Shift / Alt = faster) |
| Left/Right, Tab / Shift+Tab | Cursor field / channel |
| Shift+Left/Right, Alt+Left/Right | Song position / pattern number at this position |
| Ctrl+Left/Right, numeric keypad | Select patch (keypad layout as in pt2-clone, Enter = next bank of 16) |
| Ctrl+0..9 | Edit step |
| 0-9, A-F on patch/effect fields | Hex entry (edit mode) |
| Del / Alt+Del / Shift+Del | Clear note+patch (or effect on effect fields) / effect / all |
| Ins | Insert a row in the channel |
| Shift+Enter / Shift+Bksp | Insert / delete row in the channel |
| Alt+Enter / Alt+Bksp | Insert / delete row in all channels |
| Enter / Bksp | Play the row and step down / step up |
| F3 F4 F5 | Cut / copy / paste channel (Alt = whole pattern, Ctrl = effects only) |
| F6-F10 | Go to row 0/16/32/48/63 (Shift = store row, Alt = play from it, Ctrl = record from it) |
| Shift+0..9 / Alt+0..9 | Store effect / insert stored effect |
| Alt+\ | Copy the effect from the row above |
| Ctrl+B C X P J | Mark block / copy / cut / paste / join-paste (empty cells don't overwrite) |
| Ctrl+D I | Delete block (pull up) / insert block (push down) |
| Ctrl+H L | Transpose block up / down |
| Ctrl+K | Kill to end of channel |
| Ctrl+Ins / Ctrl+Del | Insert a copy of the current song position / delete it |
| Ctrl+U | Undo the last pattern edit |
| Ctrl+A / Ctrl+Q, Alt+Z X C V | Mute channel / unmute all, toggle channels 1-4 |
| Ctrl+S | Save song to its file |
| Alt+D / Alt+S | Disk Op / patch editor (press again, Esc or joypad START to go back) |
| Esc | Back to the pattern editor; clears the block mark |
| Alt+O / Alt+K | Toggle key-off recording / clear current patch |

Differences from PT 2.3: F1/F2 step the keyboard octave (0-7) instead of choosing
between PT's two ranges, because the Uzebox covers many more octaves. The sample editor
is replaced by the patch editor. To fit 60KB there is no help screen (the bottom line
shows the main keys), no position editor screen (use the panel and Ctrl+Ins/Del), and
no Left Amiga transpose keys (use a block and Ctrl+H/L).

### Mouse or joypad (port 1)

Questions show clickable **YES / NO** buttons on the status line (keyboard: Y/Enter or
N/Esc), and name prompts show **OK / CANCEL** (keyboard: Enter / Esc).

Left click presses panel buttons and the `-+` value buttons (right click = steps of 10),
moves the pattern cursor (right click plays that row), selects patches in the list
(right click previews), toggles channel mute on the channel header, and picks files in
Disk Op (click again to load). `POS +/-` inserts (left) or deletes (right) a song position.
Disk Op and the patch editor have an **EXIT** button at the right of their header line;
clicking their panel button (DISK OP / PATCH ED) again also goes back.

The SNES mouse is read with the hardware-tested timing of Fear Campaign (Hyperkin mice):
sample right after the clock falls, about 6.6us per bit, once per frame in the main loop.

With a joypad instead, the D-pad moves the pointer one character (hold to repeat, hold Y
for 4 at a time), **A** = left click, **B** = right click and **START** = Esc: it leaves
Disk Op and the patch editor and cancels questions and name prompts. **SELECT** starts and
stops the song (like PLAY), and **L** / **R** change the pattern number at the current song
position (like PATT `-+`; hold to repeat). START+SELECT+Y+B together is the usual Uzebox
soft reset, back to the bootloader. The PS/2 keyboard stays on port 2.

## Effects

| | |
|---|---|
| `Cxx` | Volume 00-40. With a note it sets the note velocity, without one it sets the playing note's volume |
| `Axy` | Volume slide up x / down y per tick |
| `EAx` / `EBx` | Fine volume up / down |
| `ECx` | Cut the note at tick x |
| `EDx` | Delay the note by x ticks |
| `E9x` | Retrigger every x ticks |
| `7xy` | Tremolo, rate x and depth y |
| `8xx` | Channel volume 00-7F |
| `Bxx` | Jump to position xx |
| `Dxx` | Break to row xx (decimal) of the next position |
| `Fxx` | 01-1F speed (ticks per row), 20-FF tempo, `F00` ends the song |

Ticks are video frames. Tempo 150 is one tick per frame (the default, speed 6 = 10 rows/s);
lower tempos skip frames.

The effects only use operations the kernel's music player also has (note on/off,
program change, CC7 volume, CC11 expression, CC92/CC100 tremolo). That is why the
export plays exactly like the tracker.

## Demo song and default patches

`sd/` holds the files for the root of the SD card, including `UzeTracker.uze`:

* `PATCHES.INC` is the default patch bank, loaded automatically at start-up. 00-09 are the
  demo song's patches (tremolo lead, twang and echo guitar, bass, organ pad, kick, snare,
  hat, crash, whoosh) and 10-15 are general-purpose patches (piano, strings, square lead,
  pluck bass, bell, laser).
* `ORBIT.MID` is "Orbit Seven", an original 75-second instrumental in an early-60s
  space-age style (40 bars, 128 BPM, a key change up a tone). It uses the Uzebox channel
  layout, so it imports 1:1: Disk Op, MIDI, ORBIT.MID.
* `ORBIT.UZT` is the same song saved by UzeTracker, and `ORBIT.INC` is its export for
  games: `InitMusicPlayer(patches); StartSong(song_orbit);` with `PATCHES.INC`.

`demosong/make_demo.py` generates `ORBIT.MID` and `PATCHES.INC`, so the arrangement and
patches are easy to change. Patch levels are scaled so four channels together don't clip
the mixer.

## Patch editor (Alt+S)

It edits the current patch's command list (`WAIT frames, COMMAND, PARAM`, ending in `PATCH_END`):

* Space switches between **PLAY** (the music keyboard and MIDI preview the patch) and **EDIT**
* Up/Down/Left/Right select line and field. `=` / `-` (keypad `+`/`-`) change the value, Shift = 10
  (on the command field they step through the commands). `N` negates a signed parameter.
* Ins inserts a command, Del deletes one, Tab switches WAVE / NOISE, Alt+N renames,
  Enter plays C-4 while held
* Mouse: click a field to select it, then left/right click to change it. The header line
  has the patch name (click to rename), the WAVE / NOISE type, PLAY / EDIT and **EXIT**

Edits are heard on the next note. Up to 31 commands are stored. The playback buffer
holds the first 20 commands, and the editor marks any command past that with `!`.
Wave and noise patches are supported. PCM patches (channel 5) are not, because the
tracker runs 4 channels (see Limitations).

## Disk Op (Alt+D)

Shows the card's `.UZT` songs, `.INC` patch banks or `.MID` MIDI files, up to 96 files
in the card's root folder, in name order: 45 to a page, in three columns of 15. The header
line has a button for each list and action below, **<** and **>** for the previous and next
page, and **EXIT**.

| Key | |
|---|---|
| Tab | Next list: SONGS, PATCHES, MIDI |
| Up / Down, Home / End | Move through the list |
| Left / Right | Previous / next column |
| PgUp / PgDn | Previous / next page |
| Enter / L | Load the song or patch bank, or import the MIDI file |
| S | Save song as `NAME.UZT` |
| P | Save patches as `NAME.INC` |
| X | Export song as `NAME.INC` |
| N | New song (keeps patches) |
| R | Re-mount the card |

At start-up, `PATCHES.INC` is loaded from the card if it exists.

### Patch banks (.INC)

The parser reads the usual Uzebox layout: `const char name[] PROGMEM = {...};` arrays
with numbers (decimal/hex/negative), `PC_*` names and `PATCH_END`, and the
`const struct PatchStruct patches[] PROGMEM = {{type,pcm,name,...},...}` table. The table
gives patch numbers and types. Without a table, arrays are numbered in file order.
A `//` comment just before an array becomes the patch name. Saved files have the same
layout, so they drop straight into a game.

### MIDI import

Standard MIDI files (format 0 or 1, not SMPTE timing) become a new song; the patches
are kept.

* **No file size limit.** The file is streamed from the card twice (pass 1 finds the
  channels in use, pass 2 writes notes), so nothing is buffered. What limits a file is
  the song length: 80 patterns x 64 rows = 5,120 rows = 1,280 quarter notes (320 bars of
  4/4, about 10.5 minutes at 120 BPM), or 255 patterns (about 34 minutes) with 8 MB of SPI
  RAM. Anything later is cut, and the status line says so.
* 4 rows per quarter note (16th notes) at speed 6, so tracker tempo = MIDI BPM. Shorter
  notes and triplets are rounded to the nearest 16th.
* Channels: if all notes are on MIDI channels 1-4 the file is treated as a Uzebox
  song (channel n -> tracker channel n, channel 4 = noise where the note number picks the
  patch, as in the kernel). Otherwise the first three melodic channels go to channels
  1-3 and General MIDI drums (channel 10) go to the noise channel. Other channels are dropped.
* One note per channel per row (the first wins). Program change -> patch number,
  velocity below 127 -> `Cxx`, note-off -> `OFF`, later tempo changes -> `Fxx` in channel 1.
* Sysex, controllers and pitch bend are ignored.

Pick patches that suit the file (e.g. load the game's patch bank first).

### Song export

The exporter runs the song through the same player code and records every kernel call.
The result is the kernel MIDI-engine stream (60 ticks/s) that `midiconv` makes, with
`S`/`E` loop markers where the song loops back (end of the order list, or a backwards `Bxx`).
Running status keeps it compact. Use it with the default `MUSIC_ENGINE=MIDI`. Patch numbers
in the song are the tracker's patch numbers, so use the patch bank saved from the same session.
On the noise channel the note number picks the patch, as the kernel does. An export
can be up to 28 KB, more than a game's flash usually has room for.

The tracker plays at the kernel's default master volume (`DEFAULT_MASTER_VOL`, 0x6F), the
level games run at, so a song sounds as loud in the tracker as it will in a game. Versions
before 1.2.2 played at 0xFF, about 2.3 times louder.

## Building

It is currently required that you patch your Uzebox kernel before you build UzeTracker.

Copy `uzebox-kernel.patch` into the root of your Uzebox repository source tree and run:

`git apply uzebox-kernel.patch`

To patch your Uzebox kernel for use with UzeTracker. See below for details of what this patch does.

Copy the UzeTracker dir within the UzeTracker repo into your uzebox/demos dir then run:

```
cd demos/UzeTracker/default
make clean
make
```

The Makefile packs `UzeTracker.uze` with the `packrom` in the Uzebox tree's `bin/` (built by
the tree's top-level `make`) or, if that isn't there, the one on your `PATH`
(`make PACKROM=/path/to/packrom` picks another).

## Kernel changes (`uzebox-kernel.patch`)

Two opt-in options. With the defaults the kernel behaves exactly as before.

* `PATCH_STREAM_CALLBACK=1`: patch command streams are not read from flash. On each
  trigger the kernel calls `const char* PatchStreamCallback(u8 channel, u8 patch)`, and the
  application returns a RAM copy of the stream. UzeTracker copies the patch from SPI RAM
  into a 64-byte per-channel buffer. All stream reads go through `PATCH_STREAM_READ()`.
* `SONG_PLAYER=0`: leaves the song player out of `ProcessMusic` (about 500 bytes) for
  programs that sequence notes themselves.

UzeTracker's copy of the mode 80 variant has one fix: the end-of-frame cursor restore
is skipped while `m80_cursor` is NULL. The video interrupt runs before `main()`, and a
NULL cursor made it write through a garbage pointer. UzeboxPC's copy has the same
latent bug.

## Limitations

* 255 patterns and 255 song positions at most (80 patterns with 128 KB of SPI RAM).
* 4 channels: 3 wave and 1 noise. With PCM channel 5 and the UART, the inline mixer
  needs more HSYNC cycles than mode 80 leaves.
* FAT16 only (cards up to 2GB, or up to 4GB if formatted FAT16).
* No portamento, arpeggio or vibrato effects: the kernel's music player can't express them
  (patches can, with `PC_SLIDE`, `PC_NOTE_UP/DOWN` and `PC_PITCH`).
* The keyboard interface is read once a frame (as the kernel's keyboard.c recommends),
  so very fast chords are spread over a few frames.

## Testing in cuzebox-ex

Tested with cuzebox-ex in GUI mode. Headless mode shows only a black screen for mode
80 (stock UzeboxPC too). The emulator needs `spiram=2 sd=normal mouse=support
keyboard=support` in the UZE header (`gameinfo.properties` sets these) and
`SdAllowNewFiles=1` to save. Its SNES mouse is a `SuperMouse32` virtual device on port 1.
`SpiRamPagesMode=9` in its `config.cfg` gives it 8 MB of SPI RAM (3 = 128 KB).

Two patches for cuzebox-ex fix emulator issues that showed up. `cuzebox-ex-input-fixes.patch`:

* The PS/2 table has no Esc, F1-F12, Caps Lock, Right Ctrl, Right Alt, Win, Menu, keypad
  `/` and keypad Enter, and maps Home to the Left-arrow code. Without the patch, Esc,
  F1-F10, play song and play pattern don't work in the emulator (Alt+D / Alt+S or the EXIT
  buttons still leave Disk Op and the patch editor). While a game uses the keyboard,
  cuzebox-ex passes Esc to it instead of quitting.
* `SuperMouse32` inverts the motion bits twice (idle reads 0xFFFF), so movement comes out
  reversed and noisy for code that reads the mouse like the kernel and Catacombs do.

`cuzebox-ex-vfat-fix.patch`: files over 32 KB saved to the emulator's SD folder lost data
at the start of their second and later 32 KB clusters. UzeFS writes a new cluster's first
sector before linking the cluster in the FAT, and the emulator wrote a stale copy of that
sector back over the file at the next directory update. Real SD cards aren't affected.

To build cuzebox-ex with both patches on Linux, you need a C compiler, GNU Make and the SDL2
and ALSA development libraries (on Debian or Ubuntu: `sudo apt install build-essential
libsdl2-dev libasound2-dev`). From the folder that holds your UzeTracker clone:

```sh
git clone https://github.com/weber21w/cuzebox-ex.git
cd cuzebox-ex
git apply ../UzeTracker/cuzebox-ex-input-fixes.patch ../UzeTracker/cuzebox-ex-vfat-fix.patch
make
```

This builds the `cuzebox` executable in the cuzebox-ex folder. To run UzeTracker:

```sh
./cuzebox ../UzeTracker/sd/UzeTracker.uze
```

The folder holding the `.uze` file becomes the emulated SD card, so the songs and patches
in `sd/` show up in Disk Op. cuzebox-ex's own [building guide](https://github.com/weber21w/cuzebox-ex#building)
covers Windows and macOS builds.
