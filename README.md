# ESQ-1 for the FM-1

**The 1986 Ensoniq ESQ-1 as an engine for the M-VAVE FM-1.** After the SID, Bob Yannes designed the Ensoniq 5503
"DOC" and the synthesizer around it: eight voices, each three wavetable oscillators into an analog four-pole
filter, with four envelopes, three LFOs and fifteen modulation sources. This is that voice in integer C for the
FM-1's JieLi AC791N, as a module for [fm1-dock](https://github.com/joakimeriksson/fm1-dock).

**Status: it plays on the emulated FM-1; it has not been on a real one. Against a real ESQ-1 it has been compared
only through recordings of the factory programs, for the filter's place, the LFOs' rates and the pan.** The engine passes its own checks on this computer (`tests/check.py`: 29 of the engine, then the
module's panel, MIDI, SysEx and saving against a host of stubs, under the address and undefined-behaviour
sanitizers), and the module runs all forty built-in programs in
[fm1-emu](https://github.com/joakimeriksson/fm1-emu) with eight keys held: the worst block takes 24 % of the
5.8 ms it has, on one core, with no overrun (28.5 % since the filter's overdrive and the output stage are in:
three programs measured again; 31.8 % while its sequencer plays an SQ-80 factory demo with the SQ-80's
waves, measured 2026-11-15). What is taken from documents and what is this port's estimate is
listed below; the estimates are the first thing to measure against an ESQ-1.

## What is in it

| | |
| --- | --- |
| `engine/esq_engine.c`, `.h` | the synth: the DOC's oscillators (16-bit frequency register, 8-bit waves read without interpolation, 8-bit volume, hard sync, AM), the filter, the amplifier and pan, envelopes, LFOs, the modulation routing, voice assignment (poly, mono with fingered glide, split, layer; eight parts, a program each, sharing the voices as the ESQ-1's eight tracks do), the program as the ESQ-1's 102 bytes |
| `engine/esq_waves.h` | the 64 KB the oscillators read (the stand-in for the ESQ-1's ROM), and which table each of the 75 waves plays in each zone of eight keys: the ESQ-1's 32 and the SQ-80's 43, whose tables a host brings (`esq_table()`; `tools/gen_waves.py`) |
| `engine/esq_tables.h` | pitch, envelope times, filter and amplifier curves, the resampler (`tools/gen_tables.py`) |
| `engine/esq_patches.h` | the forty built-in programs (`tools/patches.py`) |
| `esq1/` | the fm1-dock module: `esq_module.c`, `module.cfg` |
| `host/esq_host.c` | the engine on this computer: a bank, a program and timed events in, a WAV out |
| `tools/esq_pcb.py` | the program format and its SysEx in Python; `tools/listen.py` measures a WAV |
| `tests/check.py`, `module_test.c`, `sweep.py`, `emu.py` | the engine's checks and the module's; every program in numbers; the module in fm1-emu |
| `tools/fetch_demos.py`, `tests/recordings.py` | recordings of a real ESQ-1's factory programs into `rec/`; what they say, against the engine |
| `tools/make_demo.py`, `esq1/esq_demo.h` | the module's own demo song: Scott Joplin's "The Entertainer" (1902, public domain), its introduction and first strain arranged for the sequencer's tracks and the built-in programs |
| `tools/esq_tape.py` | an ESQ-1 / SQ-80 data cassette's recording (a WAV) back into its bytes, and forty programs out as one |
| `tools/sq80_disk.py`, `sq80_song.py`, `play_song.py`, `tests/emu_bank.py` | the SQ-80's factory disks: their banks and sequencer files out of a disk dump; a song as events, as a MIDI file, or out of a MIDI port as it goes; a bank into the emulated FM-1 |

## Build and check

    ./build.sh            # tables, waves, programs, build/esq_host
    ./build.sh test       # tests/check.py (needs uv, for numpy)
    ./build.sh module     # build/esq1.dock, and a dock image with it for fm1-emu
    ./build.sh emu 12 31  # the module on the emulated FM-1: programs 12 and 31 (all forty without numbers)

The module needs a fm1-dock checkout (`DOCK`, default `~/work/fm1-harbor-proc`) and its JieLi toolchain (Docker
on a Mac). The checkout is copied to `build/dock` and built there; nothing is written into it.
`build/esq1.dock` goes on an FM-1 that runs fm1-dock with its `tools/dock.py deploy`.

Play it in the emulator's window (after `./build.sh module`; in the dock: HOME, PRESETS one step to ESQ-1, HOME):

    cd build/dock && ~/work/fm1-emu/target/release/fm1-live --bin build/fm1-dock_xip.bin --midi all --flash ../emu_flash.bin

Listen to one program: `build/esq_host build/factory.bin 12 out.wav 0:on:48:100 0:on:55:100 1500:off:48 1500:off:55 3000:end`
(the events are in `host/esq_host.c`). A bank can also be an ESQ-1 SysEx file.

## The waves

The ESQ-1's sound is its wave ROM, 64 KB that are Ensoniq's. They are not in this repository. Put dumps of
your own ESQ-1's two wave ROMs in `rom/` ([rom/README.md](rom/README.md)) and everything is built with them.

Without them the engine reads a **stand-in** that `tools/gen_waves.py` computes: the same 82 raw waves at the
same pages, sizes and resolutions, each with a spectrum after its name (the saws and squares band-limited for
the keys they serve, the pulses, the formants fixed in Hz, the piano's four-cycle tables). It has the ESQ-1's
layout and kinds of wave, not its samples: SAW, SQUARE, SINE and the like are close by nature; PIANO, VOICE,
BELL and the other sampled ones are only of the same kind.

With the ROMs (checked 2026-11-15, the dumps MAME knows by their CRC): the pitched tables hold the cycles the
engine's pitch assumes (one in a resolution-1 table, four in the low piano's), no byte is the DOC's stop mark,
and `tests/check.py` passes as it does with the stand-in.

The layout (which raw wave a wave plays in each zone, each raw wave's page and size) is from Rainer Buchty's
tables at [buchty.net/ensoniq](http://www.buchty.net/ensoniq/).

### The SQ-80's waves

The SQ-80 (1987) is the ESQ-1 with three more wave ROMs: the same 32 waves and 43 further ones, among them
sampled attacks and drums. With the SQ-80's four wave ROMs in `rom/` (`2202.bin` .. `2205.bin`; the first is the
ESQ-1's) the build is the SQ-80's: 75 waves in 256 KB, from the same tables. What that adds to the engine:

- a raw wave has a tuning of its own (semitones and 1/256 semitone: a sample is not recorded at the key's pitch);
- a table with a zero byte in it plays once, to there (the DOC stops an oscillator on a zero byte), and from
  its start at every key. The attacks and drums whose tables have no zero byte play once to the table's end:
  the manual says of all of them that they "play through once and stop", so the OS must run them in the DOC's
  one-shot mode. Which ones those are is taken from the manual's two lists, not from the OS;
- in fm1-emu's image the first and the last ROM are copied to RAM and the other two (attacks and drums, read
  once from end to end) are read from the flash; on a real FM-1 the four do not fit, and a song brings the
  tables it plays (below, "Passing it on, and the real waves on an FM-1").

## The SQ-80's factory demos

Ensoniq's demo songs came on the SQ-80's disks. Three of them are at buchty.net as disk dumps (VSD-2
"Essential 1", VSD-3 "Performance 1", VSD-99): eight sequencer files with 45 songs, and the banks they play.
They are Ensoniq's and their authors': `rec/` holds them, not this repository.

    tools/fetch_sq80.py                                                # the ROMs and the disks, from buchty.net
    tools/sq80_disk.py rec/sq80/vsd-2.gz --out rec/sq80/vsd-2          # INTERNALS.bnk, INT_DEMO_2.sng, ...
    tools/sq80_song.py rec/sq80/vsd-2/INT_DEMO_2.sng                   # its songs and sequences
    tools/sq80_song.py rec/sq80/vsd-2/INT_DEMO_2.sng 0 --events build/demo/s.txt
    build/esq_host rec/sq80/vsd-2/INTERNALS.bnk 0 build/demo/s.wav @build/demo/s.txt     # the engine plays it
    tools/demo_wavs.py rec/sq80/vsd-2/INT_DEMO_2.sng rec/sq80/vsd-2/INTERNALS.bnk build/demo/all   # all its songs

    python3 tests/emu_bank.py rec/sq80/vsd-2/INTERNALS.bnk --multi     # the bank into the emulator's INT; MULTI
    (start fm1-live as above)
    uv run --with python-rtmidi tests/emu_send.py rec/sq80/vsd-2/INT_DEMO_2.sng          # the file to the module
    (PLAY, or: uv run --with python-rtmidi tests/emu_send.py --play 0)                   # its sequencer plays it
    uv run --with python-rtmidi tools/play_song.py rec/sq80/vsd-2/INT_DEMO_2.sng 0       # or: this computer plays
                                                                                         # it over MIDI (MULTI)

**The module's sequencer plays these files itself**: send a `.sng` (on an FM-1: `tools/dock.py send`, or the
dock's page), press PLAY. Better, send a `.sqpack`: the same file with the bank it plays after it (70128 bytes;
`tools/sq80_disk.py --out` writes one for each sequencer file of a disk), and its songs play their own programs
without INT being touched. So a demo disk is one download from buchty.net, one `tools/sq80_disk.py`, one file to
send. Until a file comes the sequencer has the module's own song, "The Entertainer" (`tools/make_demo.py`: the
notes are Joplin's, the bass, the drums and the marimba this port's), which is the one demo this repository can
hold: Ensoniq's are theirs and their authors'.
It runs inside the audio interrupt, a clock (1/24 of a quarter note) on its own frame; a sequence sets its
tracks' programs from INT and their levels; a song goes through its steps with their repeats and transposes; a
sequence alone goes round until PLAY. The file is kept in RAM (66 KB: a module's settings and bank records are
too small for it), so it is sent again after a power-off. It only plays: no recording, no editing yet. The bar
on its page takes four quarters a bar for granted.

**Data cassettes.** `tools/esq_tape.py TAPE.wav OUT.bnk` reads a recording of an ESQ-1 data tape: biphase mark at
1260 bits a second, blocks of 256 bytes between flags with a parity bit a byte and a checksum a block (the tool's
header has the format). Checked on a recording of the factory programs' tape (vintagesynth.com's
`ESQ-1_Factory_Patches.zip`): seventeen blocks with every parity bit and checksum right, and the forty programs
are byte for byte the factory bank's SysEx. A tape of sequences (the ESQ-1's own demo is on one) has not been
seen: its blocks will read the same way, what is in them is to be found out then.

Nothing documents the sequencer's memory; `tools/sq80_song.py` has what the files show (its header lists the
format). Every sequence of the eight files comes out at exactly its header's count of bars, which is the check
there is. Known about it: notes with key, five bits of velocity, track and length; key pressure; the pitch and
mod wheels; a tempo and eight tracks' programs and MIX a sequence; a song's steps with repeats and transpose.
Taken for granted: key 0 is A0 (the drum tracks then play kick, hi-hat and snare where DRUMS1-5 have them, and
the keyboard's lowest key is the kick); velocity n is MIDI 4 n + 3; a track plays its program without its split
and layer. Not understood: an event 0xF1 with two bytes in sequences longer than 16 bars (skipped), the byte
that should be the time signature, a track's status byte.

## The programs

A program is the ESQ-1's own 102 bytes, so the module takes ESQ-1 SysEx: send a `.syx` with fm1-dock's
`tools/dock.py send FILE`. One program replaces the one in hand (SAVE keeps it); an All Program Dump replaces
INT 1-40. `build/factory.syx` is the built-in bank as such a dump, for an ESQ-1 or a librarian.

The forty built-in programs were written for this port, in the ESQ-1's idiom (an oscillator at LEVEL 0 brought
in by an envelope, LFO 1 as the wheel's vibrato). They are not Ensoniq's factory programs. They were balanced
with the stand-in waves and by numbers (`tests/sweep.py`), not by ear.

The byte layout follows the SQ-80 manual's "Program Control Block" and was checked by decoding a dump of the
ESQ-1's factory bank: names, waves, sources and values all come out sensible. That dump corrected one thing
against the manual's drawing: an LFO's modulation source has its high half in the L1 byte.

## On the FM-1

    Keys          play, eight voices; velocity and pressure where the FM-1 senses them
    OCT- / OCT+   the keys' octave
    PRESETS       the program: INT 1-40 (yours, kept in flash), then ROM 1-40 (built in)
    HOME          the program page, ten names as the ESQ-1 shows them; ALGORITHM there moves ten at a time
    EDIT          OSC 1, 2, 3        SCL   DCA 1, 2, 3, DCA 4      FX    FILTER
    ENV           ENV 1, 2, 3, 4     LFO   LFO 1, 2, 3             GLO   MODES, SPLIT/LAYER, MASTER
    SEQ           the sequencer's page (song, step, sequence, bar, tempo: the ESQ-1's LOCATE page; SELECT picks
                  the song), then the eight tracks: their programs, their MIX, their MIDI channels
    PLAY          starts and stops the sequencer
    SELECT        the cursor on a page; KNOB1..4 turn the four parameters of its group (marked 1-4);
                  ALGORITHM turns the one under the cursor
    SAVE          the program in hand into INT, at its number
    REC           COMPARE: the program as stored, and back
    ARP           all notes off

The screen is drawn as the ESQ-1's fluorescent display: fourteen segments a character, blue-green, the selected
parameter underlined (the layout is the FM-1's: two columns of five, not the ESQ-1's two rows of forty).

MIDI: notes, the pitch wheel, CC 1 the mod wheel, CC 4 the pedal, CC 7 the level, CC 64 sustain, the external
controller (MASTER's XCTRL, CC 2 as set), channel and key pressure, program change 0-79, CC 123.

MASTER's MIDI is OMNI (every channel plays the program in hand) or MULTI, the ESQ-1's mode of that name: each of
the eight tracks hears its own channel (1 to 8 to start with) and has its own program, level, wheel, pedals and
bend; the eight voices go to whatever notes come, the oldest released one first. Track 1 is the program in hand,
with its split and layer, and the FM-1's keys always play it; tracks 2 to 8 play one program each. With this an
external sequencer plays the module as the ESQ-1's own sequencer played the ESQ-1.

## How it works

The engine runs at the DOC's own rate, 8 MHz / 8 / 26 = 38461.5 Hz (24 oscillators), and resamples its mix to
44100 Hz with a 16-tap windowed sinc in 256 phases. A voice's frame is three table reads and multiplies, the
filter's four one-pole stages with the resonance solved ahead (no delay in the loop), and the amplifier into
the stereo mix. Envelopes, LFOs and the routing run once every 32 native frames (1202 Hz). The wave ROM and
the resampler's table are copied to RAM and the two frame loops run from RAM, out of the flash cache's way.

**From documents**

- the DOC: 16-bit frequency register with f = FS * FR / 2^(17 + resolution), 8-bit waves, no interpolation,
  8-bit volume, sync and AM as MAME's `es5503.cpp` has them (with AM on, oscillator 1 itself is silent);
- the wave layout (Buchty), the program's bytes and the envelope times (the SQ-80 manual's chart: 0.02 s at
  TIME 3, doubling every six steps to 20.48 s at 63);
- the analog side, from the CEM3379's data sheet and the ESQ-1's schematic (both at buchty.net):
  - the cutoff's slope: Gm = 200 umho exp(Vfc / 28.5 mV) into 33 nF, and Vfc from the DAC through 20K, 1K to
    ground and 56K to -5 V: 21.6 DAC steps an octave (where the scale sits is measured, below);
  - the pan: complementary gains, straight between 1 V and 3.5 V and exponential beyond;
  - four equal poles with the feedback through a VCA that also takes a share of the input, so the passband
    drops 6 dB at self-oscillation, not 14;
  - the overdrive: 1 % THD at the nominal input and an output swing 1.85 times the nominal, as one cubic;
  - the amplifier's curve (exponential under 0.2 V, linear above), the 3.3 uF coupling into it (6 Hz), the RCs on
    its and the pan's control voltages (2 ms, 4.7 ms), and the output stage's two lowpasses (20.8 and 15.4 kHz).

**Measured** on recordings of a real ESQ-1's forty factory programs (synthmania.com/esq-1.htm; `tools/fetch_demos.py`
gets them into `rec/`, `tests/recordings.py` prints the comparison with the engine playing the same programs)

- the filter's place: 21 Hz at FREQ 0. SHAKER's noise (FREQ 90, nothing moving the cutoff) knees at 7 kHz, KALMBA
  (FREQ 67) at 1.5 kHz, SNAPS1 (FREQ 21 + velocity) up to 5 kHz. The schematic's nominal parts alone would give
  51 Hz: the ESQ-1's OS tunes each voice's filter at power-on and puts the scale lower. MAME has 5 Hz;
- LFO rates: 0.286 Hz a step of FREQ from 5.3 (0.25 Hz at 6, 1.84 at 12, 3.8 at 18), read off eleven programs
  that pan with a triangle LFO, ORGAN1's tremolo and ECHO#'s echoes. Outside FREQ 6..18 the line is carried on;
- an LFO's swing: a quarter of its level, with the chip's pan law: a full pan LFO moves the balance 0.36 to 0.45
  either way in the recordings, 0.32 to 0.35 in the engine.

**Estimates of this port** (nothing measured on an ESQ-1 behind them)

- resonance: RES 31 as 2.42 V on the chip's pin, which self-oscillates at 2.8 V (typical): the pin has the DAC
  direct, and the ESQ-1 does not self-oscillate, so its OS stops short somewhere; RES * 4 DAC steps is a guess;
- the level into the filter: one oscillator at full level taken as the chip's nominal input (the manual: one
  alone can be at full volume, three wide open clip);
- depths: a source at 63 with a depth of 63 moves the pitch 31 semitones (so KYBD2 at -63 holds an oscillator
  still, as the factory piano's hammer uses it), a DCA 63 levels, the cutoff 63 FREQ units, the pan all the way;
- an LFO's DELAY (0.7 * DELAY levels a second), GLIDE, the VEL2 and exponential velocity curves, TK and T1V's
  reach (KICK's decay is 0.07 s in the recordings, 0.045 to 0.06 s here), the second release's tail;
- the control rate: 1202 Hz here; the 6809's was slower, which TIME 0 and fast LFOs would show;
- the cutoff and the gains are interpolated, not held to their DACs' 256 steps;
- the multisample zone follows the key plus the oscillator's octave and semitone, not the key alone;
- a track's MIX (and CC 7) scales ENV 4's value at the final amplifier's DAC: the ESQ-1 has no other place for
  it, but its curve is not measured.

## Passing it on, and the real waves on an FM-1

    ./build.sh site       # build/site/: esq1.dock (the stand-in waves whatever is in rom/, The Entertainer in it)
                          # and the module's page for fm1-dock's site (esq1.html, esq1.js, esq1pack.js, esq1tables.js)

The build checks that the module holds none of the ROMs' bytes and fits a deploy (272 KiB); `site/esq1.json` is
its entry in fm1-dock's catalog, and `tools/site_files.py --to DOCK/docs` copies the files into a fm1-dock
checkout. That module is this repository's own from end to end. Ensoniq's material is linked, never carried: the
wave ROMs and the factory disks are at buchty.net, and whoever has them gives them to the module.

**A pack** is how. The SQ-80's ROMs are 256 KB and a module has 272 KiB of RAM in all, so the four ROMs never fit,
in flash or in RAM. But a song's programs read only some of the tables: a pack ("ESQP", `tools/esq_pack.py`,
`esq_module.c`'s `data()`) holds the pages of the ROMs that one song's programs read, the song's own sequences
and its bank, and goes into the module's RAM: 220 KiB for waves and sequences together. Every one of the
factory disks' 45 songs fits (the largest wants 197 KiB of waves), and the ESQ-1's ROM goes along whole when
there is room, so the keys play any program meanwhile. A pack of the ESQ-1's ROM alone gives the keys the real
waves. Nothing of it is written to flash: after a power-off the module has its stand-in waves and its own song.

- **The page** (`site/`, on fm1-dock's site as esq1.html): the visitor drops the ROMs' and the disks' files as
  downloaded (zip, gz), the page unpacks them in the browser (`esq1pack.js`: the disk format, the packs), keeps
  them in the browser's storage, lists the songs, and a press sends one to the FM-1 and plays it. `tests/check.py`
  holds the page's builder to `tools/esq_pack.py`'s bytes, under Node.
- **From here**, to a real FM-1 over USB (4 to 7 s a song):

      ./build.sh fm1song            # the packs in rec/sq80 and their songs
      ./build.sh fm1song 3 7        # pack 3's song 7, with its waves, playing
      ./build.sh fm1song waves      # the ESQ-1's ROM alone; `own`: the module's own waves and song again

- **In fm1-live**, the module built with the SQ-80's four ROMs (315 KB: more than a deploy takes, so only the
  emulator's image has it) plays a `.sqpack` (the sequences and a bank, no waves) sent over the IAC bus:

      ./build.sh pack               # the packs and their songs
      ./build.sh pack 3 6           # pack 3 into the running fm1-live (40 s at a DIN jack's pace), song 6 playing

`./build.sh fm1` is the module with the ESQ-1's ROM in its flash (build/fm1/esq1.dock, 120 KB, not for passing
on): the real ESQ-1 waves at every power-on, and packs bring the SQ-80's.

Measured on an FM-1 (fm1-dock 0.9.0, 2026-11-16): The Entertainer 47.5 % of a block at worst, the factory demos
47 to 55 %, no overrun. fm1-emu says 26 % for the same song: the real thing is slower than the emulator.

## Releases

A release is a tag `vX.Y.Z` and the module `./build.sh site` makes at it. `./build.sh release` builds that, checks
it, and leaves `build/release/esq1-X.Y.Z.dock` with its notes (`site/RELEASE.md`'s part for the version) for a
GitHub release; `tools/site_files.py --to DOCK/docs` puts the same module and the page into fm1-dock's site,
whose catalog entry (`site/esq1.json`) names the version. The module's own number (module.cfg's `version`, what
the FM-1 lists) goes up when a saved record's layout changes.

## Not there yet

- the sequencer's recording and editing (it plays the ESQ-1's and SQ-80's files), its MIDI clock in and out;
- the SQ-80's waves in the stand-in (they are there with the SQ-80's ROMs only), its disk drive;
- parameter changes over MIDI (the ESQ-1's parameter numbers on CC 98 / 99);
- the ESQ-1's waves beyond 31 (the "hidden" ones read the OS ROM as a table: they play SAW here);
- a comparison with a real ESQ-1, or with MAME running its OS, which would settle the estimates above.

## Licence

GPL-3.0-only ([LICENSE](LICENSE)), as fm1-dock, whose module interface the module includes.
