# ESQ-1 for the FM-1 — notes for working on it

Read README.md first: what is from documents, what is an estimate, what is not there. This file is what the
code does not say.

## Rules

- **No Ensoniq data in the repository.** The wave ROMs go in `rom/` (ignored) and their header to `build/`;
  `engine/esq_waves.h` is always the computed stand-in (`tools/gen_waves.py --stand-in`). The built-in programs
  are this port's own. A real factory dump is a test vector outside the tree, never a source for
  `tools/patches.py`.
- **The engine is integer C with no dependencies**, and the two `ESQ_HOT` loops (`voice_run`, `fir_run`) call
  nothing: they run from RAM on the FM-1, where a call into the flash does not reach. Helpers they use are
  `ESQ_INLINE`.
- **Everything that plays is touched by `esq_render()` only.** Notes, controllers and programs come in through
  the event queue and `esq_set_prog()`: the module's `ui()` / `midi()` run in the main loop, `render()` in the
  audio interrupt.
- Notes on time: fm1-dock hands MIDI over while it draws too, to a module with `HB_F_DRAW_MIDI` (fm1-dock 1.2.1 and later; older
  ones pass the flag over). So `midi()` and all it calls draws, loads and saves nothing, and what must do that waits for the
  draw's end. In an fm1-dock checkout `tests/midi_late_test.py MODULE.dock` says how long a note waits with the screen busy
  (the limit is 8 ms): run it before a release. The rules are in fm1-dock's `docs/RESPONSIVE.md`.
- An estimate changes only with a reason that is written at the table or constant it is in, and in README.md's
  list. When a measurement of an ESQ-1 (or MAME running its OS) disagrees with the engine, the engine is wrong.

## Build and test

    ./build.sh test          # the engine on this computer: all of tests/check.py must pass
    ./build.sh module        # copies $DOCK (default ~/work/fm1-harbor-proc) to build/dock and builds there
    ./build.sh emu [N ...]   # the module in fm1-emu; build/emu/panel.png, audio.wav, log.txt of the last run
    uv run --with numpy tests/sweep.py [BANK] [--chord]     # every program in numbers

- `tests/emu.py` needs a python with Pillow for the panel picture (`~/work/fm1-harbor/.venv/bin/python3`); the
  build script picks it. `--page N` presses a button first (6 EDIT, 3 SCL, 2 FX, 4 ENV, 5 LFO, 7 GLO).
- The dock's picker: HOME, PRESETS to the entry, HOME. With `--only` the image holds SINE and ESQ-1.
- The module directory is `esq1/` because fm1-dock names the `.dock` after it.
- Parts: part 0 is the keyboard's (slots 0..3: program, layer, split, split's layer), parts 1..7 one slot each
  (`ESQ_SLOT_PART`). Controllers, bend, pedal and level are a part's; tune and bend range are everyone's. The
  module's tracks (SEQ pages, MASTER's MIDI = MULTI) map a MIDI channel to a part. `--page 11` is SEQ.
- Measured 2026-11-15 in fm1-emu, eight keys held: 28.5 % of a block (one core; the second is not used). Before
  the filter's overdrive, the coupling highpass and the output lowpasses it was 24 %.
- The analog side is from `cem3379.pdf` and `esq1_analog1..3.gif` at buchty.net/ensoniq (files/ and
  files/schematics/): read the parts there before changing a constant of the filter, the amplifier or the output.
- `rec/` (ignored) holds recordings of a real ESQ-1's factory programs and the factory bank's `.syx`: test
  material, never a source for the built-in programs. `tests/recordings.py` is how a table is checked against them.
- The built-in programs were written with the stand-in waves: with the ROMs they want going over by ear.
- With the SQ-80's ROMs in `rom/` the build has 75 waves and 256 KB (`build/rom/esq_waves.h`); the stand-in in
  `engine/` stays the ESQ-1's 32. `rec/sq80/` holds the factory disks' dumps and what `tools/sq80_disk.py`
  takes out of them. `tests/emu_bank.py` writes build/emu_flash.bin: stop fm1-live first (it writes the file
  when it ends). The MIDI port for `tools/play_song.py` is the IAC bus, never `Felucca` (a real FM-1).
- The module's sequencer (`sq_*` in esq_module.c) runs in `render()` between two `esq_render()` calls, with
  `esq_direct()` around its engine calls: the queue is the main loop's. The panel only sets `sq.want`. A file is
  not trusted: every read of its memory goes through `sq_at()`, a song has 99 steps at most, a clock 400 events.
  `tests/emu_send.py` sends a file or `--play N` / `--stop` to the running fm1-live (MODULE frames over IAC).
- `rec/tape/` holds a recording of the ESQ-1's factory programs' data cassette and Buchty's tapeparser.c;
  `tools/esq_tape.py` reads it (its bank equals `rec/esq1-factory-presets.syx`'s).
- `esq1/esq_demo.h` is generated (`tools/make_demo.py`, run by build.sh): the score is in the script. Only music
  in the public domain, in an arrangement written here, goes there.
- `./build.sh site` is the only build to pass on (stand-in waves, checked for ROM bytes); it leaves build/dock
  with that build, so `./build.sh module` after it before fm1-live. `site/esq1.json` is a draft for the dock's
  catalog: the dock's repository and site are changed only when the user says so.
- `./build.sh fm1` is the module for a real FM-1 (the ESQ-1's ROM alone: with the SQ-80's it is over a deploy's
  272 KiB); it too leaves build/dock with its build. A deploy writes the FM-1's flash, and making room means
  deleting a module of the user's: ask first, every time.
- The module's RAM is one pool (`pool`, 220 KiB): the waves from its start, the sequencer's memory at its end.
  A file that goes into it (`ld`, data()) sets `ld.on` first: render() then returns at once, and the main loop
  has the engine and the pool to itself (render() is the audio interrupt, so none is under way). `esq_table()`
  and `esq_silence()` are for that state only. bss is 276.5 KB of the 278.5 a module has: the pool cannot grow.
- A pack ("ESQP") is `tools/esq_pack.py`'s and `site/esq1pack.js`'s: change the format in both and in data(),
  and tests/check.py holds the two to the same bytes. `site/` is the page's source; `tools/site_files.py --to`
  copies it into the dock's checkout (docs/), which is changed only when the user says so, and committed by them.
- On the real FM-1 a block costs about twice what fm1-emu says (47.5 % against 26 % for The Entertainer,
  2026-11-16): fm1-emu's figure is not the budget. `./build.sh fm1song` talks to the real FM-1 (hbdeploy's port).
- One update of the module on the FM-1 (of five that day) ended in fm1-dock's watchdog during the module's
  start, with both cores on; the restart was fine and it did not happen again with one core. Not explained.
- A release: the version in `site/esq1.json`, its part in `site/RELEASE.md`, a commit, `./build.sh release`,
  the tag. Publishing (a push, a GitHub release, fm1-dock's site) is the user's to say, each time.
- A synthetic keystroke (osascript) does not reach fm1-live's window: use `emu_send.py --play`, or the user.
