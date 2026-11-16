#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A song of an SQ-80 / ESQ-1 sequencer file (tools/sq80_song.py) out of a MIDI port as it goes, track n on
channel n: for the module in MULTI, with the song's bank in INT (tests/emu_bank.py for the emulator,
tools/dock.py send on an FM-1).

    uv run --with python-rtmidi tools/play_song.py FILE.sng [SONG ...] [--port NAME] [--list]

SONG: numbers from 0 or sN for a sequence, played one after another (all the songs if none is given).
--port: a part of an output port's name (default "IAC": macOS's IAC Driver, which fm1-live --midi all hears)."""
import signal, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sq80_song import Song


def messages(ev):
    for sec, kind, trk, a, b in ev:
        yield sec, {"on": [0x90 | trk, a + 21, b], "off": [0x80 | trk, a + 21, 0], "press": [0xA0 | trk, a + 21, b],
                    "bend": [0xE0 | trk, 0, a], "wheel": [0xB0 | trk, 1, a], "prog": [0xC0 | trk, a],
                    "mix": [0xB0 | trk, 7, min(a * 2 + 1, 127)]}[kind]


def main():
    import rtmidi
    a = sys.argv[1:]
    out = rtmidi.MidiOut()
    ports = out.get_ports()
    if "--list" in a or not a:
        raise SystemExit(__doc__ + "\noutput ports: " + ", ".join(ports))
    want = a[a.index("--port") + 1] if "--port" in a else "IAC"
    which = [i for i, n in enumerate(ports) if want.lower() in n.lower()]
    if not which:
        raise SystemExit(f"play_song: no output port with '{want}' in its name: {ports}")
    out.open_port(which[0])
    s = Song(a[0])
    songs = [v for v in a[1:] if v != want and not v.startswith("--")] or [str(n) for n in s.songs]

    def quiet(*_):
        for ch in range(8):
            out.send_message([0xB0 | ch, 123, 0])
            out.send_message([0xB0 | ch, 64, 0])
            out.send_message([0xE0 | ch, 0, 64])
            out.send_message([0xB0 | ch, 1, 0])
        if _:
            sys.exit(0)

    signal.signal(signal.SIGTERM, quiet)
    signal.signal(signal.SIGINT, quiet)
    for n in songs:
        ev, total = s.play(n)
        name = s.song_name(int(n)) if n.isdigit() else f"sequence {n[1:]}"
        print(f"{ports[which[0]]}: {name}, {total:.0f} s", flush=True)
        t0 = time.monotonic()
        for sec, msg in messages(ev):
            d = t0 + sec - time.monotonic()
            if d > 0:
                time.sleep(d)
            out.send_message(msg)
        time.sleep(max(0.0, t0 + total - time.monotonic()) + 1.5)
        quiet()
        time.sleep(1.0)


if __name__ == "__main__":
    main()
