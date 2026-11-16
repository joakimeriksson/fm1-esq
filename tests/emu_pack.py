#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The song packs there are (rec/sq80/*/*.sqpack, tools/sq80_disk.py's), and one of them into the running fm1-live
and playing.

    uv run --with python-rtmidi tests/emu_pack.py               the packs and their songs
    uv run --with python-rtmidi tests/emu_pack.py N [SONG]      pack N to the module (40 s), then its song SONG
                                                                (from 0; the first if not given) plays
    uv run --with python-rtmidi tests/emu_pack.py play SONG     another song of the pack that is in
    uv run --with python-rtmidi tests/emu_pack.py stop

(./build.sh pack ... is the same.) A pack's sounds are the SQ-80's: they want a module built with the SQ-80's
wave ROMs."""
import subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from sq80_song import Song

SEND = [sys.executable, str(ROOT / "tests/emu_send.py")]


def main():
    a = sys.argv[1:]
    packs = sorted((ROOT / "rec/sq80").glob("*/*.sqpack"))
    if a and a[0] == "stop":
        return subprocess.call(SEND + ["--stop"])
    if a and a[0] == "play":
        return subprocess.call(SEND + ["--play"] + a[1:2])
    if not a:
        if not packs:
            raise SystemExit("no packs: tools/fetch_sq80.py gets the factory disks, tools/sq80_disk.py --out makes packs")
        for i, p in enumerate(packs):
            s = Song.__new__(Song)
            d = p.read_bytes()
            s.mem, s.hdr = d[:65536], d[65536:66048]
            s.ptr = [s.hdr[0x39 + 2 * k] << 8 | s.hdr[0x3A + 2 * k] for k in range(80)]
            s.songs = [k for k in range(20) if s.hdr[0x115 + k] != 0xFF]
            print(f"{i}: {p.parent.name}/{p.stem}")
            print("     " + "   ".join(f"{n} {s.song_name(n)} ({s.play(n)[1]:.0f} s)" for n in s.songs))
        return 0
    p = packs[int(a[0])]
    print(f"{p.parent.name}/{p.stem}: sending (about 40 s)", flush=True)
    r = subprocess.call(SEND + [str(p)])
    return r or subprocess.call(SEND + ["--play"] + a[1:2])


if __name__ == "__main__":
    sys.exit(main())
