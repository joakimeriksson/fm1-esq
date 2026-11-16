#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A song with the waves it plays, to the ESQ-1 module on a real FM-1 (over USB, into its memory: nothing is
written to flash). What the module's page on fm1-dock's site does, from here:

    uv run --with python-rtmidi tools/fm1_song.py              the packs in rec/sq80 and their songs
    uv run --with python-rtmidi tools/fm1_song.py N [SONG]     pack N's song SONG (the first if not given), playing
    uv run --with python-rtmidi tools/fm1_song.py waves        the ESQ-1's wave ROM alone: the keys play it
    uv run --with python-rtmidi tools/fm1_song.py own | stop   the module's own waves and song again; PLAY off

(./build.sh fm1song ... is the same.) The ROMs are rom/'s; the FM-1's port is found by fm1-dock's tools (DOCK,
default ~/work/fm1-harbor-proc), and ESQ-1 has to be the synth playing."""
import os, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(Path(os.environ.get("DOCK", Path.home() / "work/fm1-harbor-proc")) / "tools"))
import esq_pack as P

ARG = 0x50515345                                    # "ESQP"
REFUSED = {2: "not a file it can play", 3: "an ESQ-1 module from before the packs: deploy the new one", 4: "it did not arrive whole",
           6: "it has no song", 7: "more waves than it has room for", 8: "a frame out of order"}


def main():
    a = sys.argv[1:]
    packs = sorted((ROOT / "rec/sq80").glob("*/*.sqpack"))
    if not a:
        for i, f in enumerate(packs):
            sng, _b = P.read_song(f)
            print(f"{i}: {f.parent.name}/{f.stem}\n     " + "   ".join(f"{n} {P.song_name(sng, n)}" for n in P.songs(sng)))
        return
    import hbdeploy as hd
    port = hd.Port(None)
    if a[0] in ("own", "stop"):
        d = port.ask(hd.MODULE, b"O" if a[0] == "own" else b"S")
        if d and d[0]:
            raise SystemExit(f"{a[0]}: {hd.status(d)}")
        return
    rom = P.roms(ROOT / "rom")
    if a[0] == "waves":
        blob, notes = P.build(rom, waves="rom1")
        what = "the ESQ-1's waves"
    else:
        sng, bank = P.read_song(packs[int(a[0])])
        n = int(a[1]) if len(a) > 1 else P.songs(sng)[0]
        blob, notes = P.build(rom, sng, bank, n, True)
        what = f"{packs[int(a[0])].stem}: {P.song_name(sng, n)}"
    t = time.monotonic()
    bad = hd.send_file(port, blob, ARG)
    if bad:
        step, d = bad
        why = REFUSED.get(d[1], f"the module's error {d[1]}") if d and d[0] == 11 else hd.status(d)
        raise SystemExit(f"{what}: {why} (at {step})")
    print(f"{what}: {len(blob)} bytes in {time.monotonic() - t:.1f} s" + "".join(f"\n  {n}" for n in notes))


if __name__ == "__main__":
    main()
