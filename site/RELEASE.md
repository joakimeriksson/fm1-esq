# ESQ-1 for fm1-dock: releases

## 0.1.0

The first one. The module `esq1.dock` (120 KiB) for fm1-dock on an FM-1 (played on fm1-dock 0.9.0):

- Ensoniq's ESQ-1 as an engine: eight voices of three wavetable oscillators, the four-pole filter and the
  amplifier after the CEM3379, four envelopes, three LFOs, the modulation routing; the SQ-80's 43 further waves
  and its envelope options when their tables are there.
- Forty programs of its own and forty in INT (yours: ESQ-1 SysEx in, one program or all forty), a program's
  parameters in pages on the FM-1's buttons and knobs.
- Eight tracks over MIDI (MASTER > MIDI = MULTI), a program, a channel and a level each.
- The sequencer plays the ESQ-1's and SQ-80's sequence files; its own song is The Entertainer (Scott Joplin,
  1902), in an arrangement written for it.
- Packs: a song with its programs and the wave tables it plays, from the module's page on fm1-dock's site or
  `tools/fm1_song.py`, into the module's memory. All 45 songs of the SQ-80's three factory disks fit.

The waves in the module are computed stand-ins: none of Ensoniq's ROMs, disks or programs is in it. With your
own wave ROMs the page sends the real ones (until the FM-1 is switched off).

Measured on an FM-1 with fm1-dock 0.9.0: 47 to 55 % of a block at worst, no overrun.

Known: the sequencer plays and does not record; the filter's resonance and some envelope times are estimates
(README.md, "Not there yet"); the module's page has been tested for what it builds (the same bytes as the
tools here), not yet by hand in a browser.
